#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

#include "platform/windows/dxgi_cursor_compositor.hpp"

namespace ghostdmi::platform::win_cap {
namespace {

std::vector<uint8_t> MakeSolidBgra(uint32_t w, uint32_t h, uint8_t b, uint8_t g, uint8_t r) {
    std::vector<uint8_t> buf(static_cast<std::size_t>(w) * h * 4U);
    for (std::size_t i = 0; i < static_cast<std::size_t>(w) * h; ++i) {
        buf[i * 4U + 0U] = b;
        buf[i * 4U + 1U] = g;
        buf[i * 4U + 2U] = r;
        buf[i * 4U + 3U] = 255U;
    }
    return buf;
}

TEST(DxgiCursorCompositorTest, HiddenOrInvalidCursorIsNoOp) {
    auto fb = MakeSolidBgra(8, 8, 10, 20, 30);
    CursorState c;
    EXPECT_FALSE(CompositeCursorOnBgra(c, fb.data(), 8, 8, 32));

    c.visible = true;
    c.shape_type = kDxgiPointerShapeColor;
    c.width = 2;
    c.height = 2;
    c.pitch = 8;
    c.shape_bytes.resize(8); // Too short (needs 16)
    EXPECT_FALSE(c.HasValidShape());
    EXPECT_FALSE(CompositeCursorOnBgra(c, fb.data(), 8, 8, 32));

    // Monochrome requires even height >= 2.
    c.shape_type = kDxgiPointerShapeMonochrome;
    c.height = 3;
    c.pitch = 1;
    c.shape_bytes.resize(4);
    EXPECT_FALSE(c.HasValidShape());
}

TEST(DxgiCursorCompositorTest, ColorCursorBlendsOpaqueSemiAndTransparentPixels) {
    auto fb = MakeSolidBgra(4, 4, 100, 100, 100);
    CursorState c;
    c.visible = true;
    c.x = 1;
    c.y = 1;
    c.width = 3;
    c.height = 1;
    c.pitch = 12;
    c.shape_type = kDxgiPointerShapeColor;
    c.shape_bytes = {
        0, 0, 255, 255,   // Opaque red
        200, 200, 200, 128, // ~50% light gray
        0, 255, 0, 0,     // Fully transparent (ignored)
    };

    ASSERT_TRUE(CompositeCursorOnBgra(c, fb.data(), 4, 4, 16));
    const auto px = [&](uint32_t x, uint32_t y, uint32_t ch) {
        return fb[(y * 4U + x) * 4U + ch];
    };
    EXPECT_EQ(px(1, 1, 0), 0U);
    EXPECT_EQ(px(1, 1, 2), 255U);
    EXPECT_NEAR(px(2, 1, 0), 150U, 2U);
    EXPECT_EQ(px(3, 1, 0), 100U);
    EXPECT_EQ(px(3, 1, 1), 100U);
    EXPECT_EQ(px(3, 1, 2), 100U);
}

TEST(DxgiCursorCompositorTest, MaskedColorCursorReplacesAndXors) {
    auto fb = MakeSolidBgra(4, 4, 0x0F, 0xF0, 0x55);
    CursorState c;
    c.visible = true;
    c.x = 0;
    c.y = 0;
    c.width = 2;
    c.height = 1;
    c.pitch = 8;
    c.shape_type = kDxgiPointerShapeMaskedColor;
    c.shape_bytes = {
        11, 22, 33, 0x00, // Replace
        0xFF, 0xFF, 0xFF, 0xFF, // XOR invert
    };

    ASSERT_TRUE(CompositeCursorOnBgra(c, fb.data(), 4, 4, 16));
    EXPECT_EQ(fb[0], 11U);
    EXPECT_EQ(fb[1], 22U);
    EXPECT_EQ(fb[2], 33U);
    EXPECT_EQ(fb[4], 0xF0U);
    EXPECT_EQ(fb[5], 0x0FU);
    EXPECT_EQ(fb[6], 0xAAU);
}

TEST(DxgiCursorCompositorTest, MonochromeCursorHandlesAllFourMaskStates) {
    auto fb = MakeSolidBgra(4, 1, 10, 20, 30);
    CursorState c;
    c.visible = true;
    c.x = 0;
    c.y = 0;
    c.width = 4;
    c.height = 2; // 1 row AND + 1 row XOR
    c.pitch = 1;
    c.shape_type = kDxgiPointerShapeMonochrome;
    // Pixel 0 (bit 7): AND=0, XOR=0 -> black
    // Pixel 1 (bit 6): AND=0, XOR=1 -> white
    // Pixel 2 (bit 5): AND=1, XOR=0 -> transparent
    // Pixel 3 (bit 4): AND=1, XOR=1 -> invert
    c.shape_bytes = {
        0b00110000, // AND row
        0b01010000, // XOR row
    };

    ASSERT_TRUE(CompositeCursorOnBgra(c, fb.data(), 4, 1, 16));
    // Black
    EXPECT_EQ(fb[0], 0U);
    EXPECT_EQ(fb[1], 0U);
    EXPECT_EQ(fb[2], 0U);
    // White
    EXPECT_EQ(fb[4], 255U);
    EXPECT_EQ(fb[5], 255U);
    EXPECT_EQ(fb[6], 255U);
    // Transparent
    EXPECT_EQ(fb[8], 10U);
    EXPECT_EQ(fb[9], 20U);
    EXPECT_EQ(fb[10], 30U);
    // Invert
    EXPECT_EQ(fb[12], 245U);
    EXPECT_EQ(fb[13], 235U);
    EXPECT_EQ(fb[14], 225U);
}

TEST(DxgiCursorCompositorTest, ClipsSafelyAtNegativeAndOverflowEdgesAndTileOrigin) {
    auto fb = MakeSolidBgra(4, 4, 50, 50, 50);
    CursorState c;
    c.visible = true;
    c.x = -1;
    c.y = -1;
    c.width = 2;
    c.height = 2;
    c.pitch = 8;
    c.shape_type = kDxgiPointerShapeColor;
    // Only bottom-right pixel (1,1) should land at (0,0) in frame.
    c.shape_bytes = {
        1, 2, 3, 255,   4, 5, 6, 255,
        7, 8, 9, 255,   200, 100, 50, 255,
    };

    const CursorRect rect = ComputeClippedCursorRect(c, 4, 4);
    EXPECT_EQ(rect.left, 0);
    EXPECT_EQ(rect.top, 0);
    EXPECT_EQ(rect.right, 1);
    EXPECT_EQ(rect.bottom, 1);

    // Composite into 1x1 cropped tile rooted at (rect.left, rect.top).
    auto tile = MakeSolidBgra(1, 1, 50, 50, 50);
    ASSERT_TRUE(CompositeCursorOnBgra(c, tile.data(), 1, 1, 4, rect.left, rect.top));
    EXPECT_EQ(tile[0], 200U);
    EXPECT_EQ(tile[1], 100U);
    EXPECT_EQ(tile[2], 50U);

    // Completely off-screen right edge returns false.
    c.x = 4;
    c.y = 0;
    EXPECT_TRUE(ComputeClippedCursorRect(c, 4, 4).empty());
    EXPECT_FALSE(CompositeCursorOnBgra(c, fb.data(), 4, 4, 16));
}

} // namespace
} // namespace ghostdmi::platform::win_cap
