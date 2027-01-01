#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace ghostdmi::platform::win_cap {

/// Pure, OS-header-free description of a DXGI output candidate.
struct DisplayDescriptor {
    std::string id;            // e.g. "\\\\.\\DISPLAY1"
    std::string friendly_name; // Optional human-readable name
    uint32_t adapter_index = 0;
    uint32_t output_index = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    int32_t desktop_left = 0;
    int32_t desktop_top = 0;
    bool is_primary = false;
    bool is_attached = true;
};

struct DisplaySelectionResult {
    bool found = false;
    std::size_t index = 0;
    DisplayDescriptor display{};
    bool used_fallback = false;
    std::string reason;
};

/// Validates H.264-compatible capture dimensions (even, >= 16x16).
[[nodiscard]] bool HasValidDisplayDimensions(uint32_t width, uint32_t height) noexcept;

/// Aligns a capture dimension down to an even value (>= 16), or returns 0 if too small.
[[nodiscard]] uint32_t AlignEvenDimension(uint32_t value) noexcept;

/// Deterministically selects a target display from enumerated DXGI outputs.
///
/// Matching rules:
/// - Only attached displays with valid even dimensions (>= 16x16) are eligible.
/// - Empty `requested_id` selects the primary eligible display (else first eligible display).
/// - Non-empty `requested_id` matches `id` or `friendly_name` ASCII case-insensitively.
/// - If `requested_id` is missing, detached, or has invalid dimensions, falls back to the
///   primary eligible display with `used_fallback = true`.
/// - Returns `found = false` if no eligible display exists.
[[nodiscard]] DisplaySelectionResult SelectDisplayTarget(
    const std::vector<DisplayDescriptor>& displays,
    std::string_view requested_id);

} // namespace ghostdmi::platform::win_cap
