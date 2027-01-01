#include "platform/windows/dxgi_cursor_compositor.hpp"

#include <algorithm>
#include <cstddef>

namespace ghostdmi::platform::win_cap {

uint32_t CursorState::VisibleHeight() const noexcept {
    if (shape_type == kDxgiPointerShapeMonochrome) {
        return height / 2U;
    }
    return height;
}

bool CursorState::HasValidShape() const noexcept {
    if (width == 0U || height == 0U || pitch == 0U || shape_bytes.empty()) {
        return false;
    }
    if (shape_type == kDxgiPointerShapeMonochrome) {
        if (height < 2U || (height % 2U) != 0U) {
            return false;
        }
        const std::size_t min_row_bytes = (static_cast<std::size_t>(width) + 7U) / 8U;
        if (pitch < min_row_bytes) {
            return false;
        }
        const std::size_t needed =
            static_cast<std::size_t>(pitch) * static_cast<std::size_t>(height);
        return shape_bytes.size() >= needed;
    }
    if (shape_type == kDxgiPointerShapeColor || shape_type == kDxgiPointerShapeMaskedColor) {
        const std::size_t min_row_bytes = static_cast<std::size_t>(width) * 4U;
        if (pitch < min_row_bytes) {
            return false;
        }
        const std::size_t needed =
            static_cast<std::size_t>(pitch) * static_cast<std::size_t>(height);
        return shape_bytes.size() >= needed;
    }
    return false;
}

void CursorState::Clear() noexcept {
    visible = false;
    x = 0;
    y = 0;
    width = 0;
    height = 0;
    pitch = 0;
    shape_type = 0;
    shape_bytes.clear();
}

CursorRect ComputeClippedCursorRect(const CursorState& cursor,
                                    uint32_t frame_w,
                                    uint32_t frame_h) noexcept {
    CursorRect rect{};
    if (!cursor.visible || !cursor.HasValidShape() || frame_w == 0U || frame_h == 0U) {
        return rect;
    }
    const int64_t x0 = static_cast<int64_t>(cursor.x);
    const int64_t y0 = static_cast<int64_t>(cursor.y);
    const int64_t x1 = x0 + static_cast<int64_t>(cursor.width);
    const int64_t y1 = y0 + static_cast<int64_t>(cursor.VisibleHeight());

    const int64_t left = std::max<int64_t>(0, x0);
    const int64_t top = std::max<int64_t>(0, y0);
    const int64_t right = std::min<int64_t>(static_cast<int64_t>(frame_w), x1);
    const int64_t bottom = std::min<int64_t>(static_cast<int64_t>(frame_h), y1);

    if (right <= left || bottom <= top) {
        return rect;
    }
    rect.left = static_cast<int32_t>(left);
    rect.top = static_cast<int32_t>(top);
    rect.right = static_cast<int32_t>(right);
    rect.bottom = static_cast<int32_t>(bottom);
    return rect;
}

bool CompositeCursorOnBgra(const CursorState& cursor,
                           uint8_t* dst_bgra,
                           uint32_t dst_w,
                           uint32_t dst_h,
                           uint32_t dst_pitch,
                           int32_t dst_origin_x,
                           int32_t dst_origin_y) noexcept {
    if (dst_bgra == nullptr || !cursor.visible || !cursor.HasValidShape() ||
        dst_w == 0U || dst_h == 0U || dst_pitch < dst_w * 4U) {
        return false;
    }

    const int64_t dst_x0 = static_cast<int64_t>(dst_origin_x);
    const int64_t dst_y0 = static_cast<int64_t>(dst_origin_y);
    const int64_t dst_x1 = dst_x0 + static_cast<int64_t>(dst_w);
    const int64_t dst_y1 = dst_y0 + static_cast<int64_t>(dst_h);

    const int64_t cur_x0 = static_cast<int64_t>(cursor.x);
    const int64_t cur_y0 = static_cast<int64_t>(cursor.y);
    const uint32_t vis_h = cursor.VisibleHeight();
    const int64_t cur_x1 = cur_x0 + static_cast<int64_t>(cursor.width);
    const int64_t cur_y1 = cur_y0 + static_cast<int64_t>(vis_h);

    const int64_t clip_left = std::max(dst_x0, cur_x0);
    const int64_t clip_top = std::max(dst_y0, cur_y0);
    const int64_t clip_right = std::min(dst_x1, cur_x1);
    const int64_t clip_bottom = std::min(dst_y1, cur_y1);
    if (clip_right <= clip_left || clip_bottom <= clip_top) {
        return false;
    }

    const uint32_t start_x = static_cast<uint32_t>(clip_left - dst_x0);
    const uint32_t start_y = static_cast<uint32_t>(clip_top - dst_y0);
    const uint32_t end_x = static_cast<uint32_t>(clip_right - dst_x0);
    const uint32_t end_y = static_cast<uint32_t>(clip_bottom - dst_y0);
    const uint32_t src_off_x = static_cast<uint32_t>(clip_left - cur_x0);
    const uint32_t src_off_y = static_cast<uint32_t>(clip_top - cur_y0);

    const uint8_t* shape = cursor.shape_bytes.data();

    for (uint32_t dy = start_y; dy < end_y; ++dy) {
        const uint32_t sy = src_off_y + (dy - start_y);
        uint8_t* dst_row = dst_bgra + static_cast<std::size_t>(dy) * dst_pitch;

        if (cursor.shape_type == kDxgiPointerShapeColor) {
            const uint8_t* src_row = shape + static_cast<std::size_t>(sy) * cursor.pitch;
            for (uint32_t dx = start_x; dx < end_x; ++dx) {
                const uint32_t sx = src_off_x + (dx - start_x);
                const uint8_t* sp = src_row + static_cast<std::size_t>(sx) * 4U;
                const uint32_t alpha = sp[3];
                if (alpha == 0U) {
                    continue;
                }
                uint8_t* dp = dst_row + static_cast<std::size_t>(dx) * 4U;
                if (alpha == 255U) {
                    dp[0] = sp[0];
                    dp[1] = sp[1];
                    dp[2] = sp[2];
                    dp[3] = 255U;
                } else {
                    const uint32_t inv_a = 255U - alpha;
                    dp[0] = static_cast<uint8_t>((sp[0] * alpha + dp[0] * inv_a + 127U) / 255U);
                    dp[1] = static_cast<uint8_t>((sp[1] * alpha + dp[1] * inv_a + 127U) / 255U);
                    dp[2] = static_cast<uint8_t>((sp[2] * alpha + dp[2] * inv_a + 127U) / 255U);
                    dp[3] = 255U;
                }
            }
        } else if (cursor.shape_type == kDxgiPointerShapeMaskedColor) {
            const uint8_t* src_row = shape + static_cast<std::size_t>(sy) * cursor.pitch;
            for (uint32_t dx = start_x; dx < end_x; ++dx) {
                const uint32_t sx = src_off_x + (dx - start_x);
                const uint8_t* sp = src_row + static_cast<std::size_t>(sx) * 4U;
                uint8_t* dp = dst_row + static_cast<std::size_t>(dx) * 4U;
                if (sp[3] == 0U) {
                    dp[0] = sp[0];
                    dp[1] = sp[1];
                    dp[2] = sp[2];
                    dp[3] = 255U;
                } else {
                    dp[0] = static_cast<uint8_t>(dp[0] ^ sp[0]);
                    dp[1] = static_cast<uint8_t>(dp[1] ^ sp[1]);
                    dp[2] = static_cast<uint8_t>(dp[2] ^ sp[2]);
                    dp[3] = 255U;
                }
            }
        } else if (cursor.shape_type == kDxgiPointerShapeMonochrome) {
            const uint8_t* and_row = shape + static_cast<std::size_t>(sy) * cursor.pitch;
            const uint8_t* xor_row = shape + static_cast<std::size_t>(sy + vis_h) * cursor.pitch;
            for (uint32_t dx = start_x; dx < end_x; ++dx) {
                const uint32_t sx = src_off_x + (dx - start_x);
                const uint8_t mask = static_cast<uint8_t>(0x80U >> (sx & 7U));
                const bool and_bit = (and_row[sx >> 3U] & mask) != 0U;
                const bool xor_bit = (xor_row[sx >> 3U] & mask) != 0U;
                if (and_bit && !xor_bit) {
                    continue; // Transparent
                }
                uint8_t* dp = dst_row + static_cast<std::size_t>(dx) * 4U;
                if (!and_bit && !xor_bit) {
                    dp[0] = 0U;
                    dp[1] = 0U;
                    dp[2] = 0U;
                    dp[3] = 255U;
                } else if (!and_bit && xor_bit) {
                    dp[0] = 255U;
                    dp[1] = 255U;
                    dp[2] = 255U;
                    dp[3] = 255U;
                } else {
                    // and_bit && xor_bit -> invert desktop pixel (e.g. I-beam cursor)
                    dp[0] = static_cast<uint8_t>(255U - dp[0]);
                    dp[1] = static_cast<uint8_t>(255U - dp[1]);
                    dp[2] = static_cast<uint8_t>(255U - dp[2]);
                    dp[3] = 255U;
                }
            }
        }
    }

    return true;
}

} // namespace ghostdmi::platform::win_cap
