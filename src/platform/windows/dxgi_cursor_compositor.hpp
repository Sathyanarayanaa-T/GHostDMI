#pragma once

#include <cstdint>
#include <vector>

namespace ghostdmi::platform::win_cap {

/// Standard DXGI_OUTDUPL_POINTER_SHAPE_TYPE values (no Win32 headers required).
inline constexpr uint32_t kDxgiPointerShapeMonochrome = 0x1U;
inline constexpr uint32_t kDxgiPointerShapeColor = 0x2U;
inline constexpr uint32_t kDxgiPointerShapeMaskedColor = 0x4U;

/// Pure, OS-header-free snapshot of the current DXGI hardware cursor.
struct CursorState {
    bool visible = false;
    int32_t x = 0;         // Top-left coordinate relative to captured output origin
    int32_t y = 0;
    uint32_t width = 0;
    uint32_t height = 0;   // Full shape buffer height (monochrome visible height = height / 2)
    uint32_t pitch = 0;    // Row pitch in bytes
    uint32_t shape_type = 0;
    std::vector<uint8_t> shape_bytes;

    [[nodiscard]] bool HasValidShape() const noexcept;
    [[nodiscard]] uint32_t VisibleHeight() const noexcept;
    void Clear() noexcept;
};

struct CursorRect {
    int32_t left = 0;
    int32_t top = 0;
    int32_t right = 0;  // exclusive
    int32_t bottom = 0; // exclusive

    [[nodiscard]] bool empty() const noexcept { return right <= left || bottom <= top; }
    [[nodiscard]] uint32_t width() const noexcept {
        return empty() ? 0U : static_cast<uint32_t>(right - left);
    }
    [[nodiscard]] uint32_t height() const noexcept {
        return empty() ? 0U : static_cast<uint32_t>(bottom - top);
    }
};

/// Computes the clipped cursor destination rectangle inside `[0, 0, frame_w, frame_h]`.
[[nodiscard]] CursorRect ComputeClippedCursorRect(const CursorState& cursor,
                                                  uint32_t frame_w,
                                                  uint32_t frame_h) noexcept;

/// Composites `cursor` onto a BGRA8 buffer whose top-left corresponds to frame coordinates
/// `(dst_origin_x, dst_origin_y)` with size `(dst_w, dst_h)` and byte pitch `dst_pitch`.
///
/// Supports:
/// - `kDxgiPointerShapeColor`: straight-alpha BGRA blend over desktop pixels.
/// - `kDxgiPointerShapeMaskedColor`: alpha==0 replaces RGB; alpha!=0 XORs RGB.
/// - `kDxgiPointerShapeMonochrome`: 1bpp AND (top half) + XOR (bottom half) masks.
///
/// Returns true if the cursor was visible, valid, overlapped the destination, and composited.
bool CompositeCursorOnBgra(const CursorState& cursor,
                           uint8_t* dst_bgra,
                           uint32_t dst_w,
                           uint32_t dst_h,
                           uint32_t dst_pitch,
                           int32_t dst_origin_x = 0,
                           int32_t dst_origin_y = 0) noexcept;

} // namespace ghostdmi::platform::win_cap
