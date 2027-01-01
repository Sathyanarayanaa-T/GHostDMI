#include "platform/windows/dxgi_display_selector.hpp"

#include <algorithm>
#include <cctype>

namespace ghostdmi::platform::win_cap {
namespace {

unsigned char ToAsciiLower(char ch) noexcept {
    return static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(ch)));
}

bool EqualsIgnoreCaseAscii(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (ToAsciiLower(a[i]) != ToAsciiLower(b[i])) {
            return false;
        }
    }
    return true;
}

bool IsEligibleDisplay(const DisplayDescriptor& d) noexcept {
    return d.is_attached && HasValidDisplayDimensions(d.width, d.height);
}

std::size_t FindPrimaryOrFirstEligible(const std::vector<DisplayDescriptor>& displays) noexcept {
    std::size_t first_eligible = displays.size();
    for (std::size_t i = 0; i < displays.size(); ++i) {
        if (!IsEligibleDisplay(displays[i])) {
            continue;
        }
        if (first_eligible == displays.size()) {
            first_eligible = i;
        }
        if (displays[i].is_primary) {
            return i;
        }
    }
    return first_eligible;
}

} // namespace

bool HasValidDisplayDimensions(uint32_t width, uint32_t height) noexcept {
    return width >= 16U && height >= 16U && (width % 2U) == 0U && (height % 2U) == 0U;
}

uint32_t AlignEvenDimension(uint32_t value) noexcept {
    if (value < 16U) {
        return 0U;
    }
    return value & ~1U;
}

DisplaySelectionResult SelectDisplayTarget(const std::vector<DisplayDescriptor>& displays,
                                           std::string_view requested_id) {
    DisplaySelectionResult result{};
    if (displays.empty()) {
        result.reason = "No DXGI display outputs enumerated";
        return result;
    }

    const std::size_t fallback_index = FindPrimaryOrFirstEligible(displays);
    if (fallback_index == displays.size()) {
        result.reason = "No attached DXGI display outputs with valid even dimensions (>= 16x16)";
        return result;
    }

    if (requested_id.empty()) {
        result.found = true;
        result.index = fallback_index;
        result.display = displays[fallback_index];
        result.used_fallback = false;
        result.reason = displays[fallback_index].is_primary
                            ? "Selected primary display"
                            : "No display marked primary; selected first valid display";
        return result;
    }

    bool matched_but_invalid = false;
    std::string invalid_reason;
    for (std::size_t i = 0; i < displays.size(); ++i) {
        const DisplayDescriptor& d = displays[i];
        const bool id_match = !d.id.empty() && EqualsIgnoreCaseAscii(d.id, requested_id);
        const bool name_match =
            !d.friendly_name.empty() && EqualsIgnoreCaseAscii(d.friendly_name, requested_id);
        if (!id_match && !name_match) {
            continue;
        }
        if (!IsEligibleDisplay(d)) {
            matched_but_invalid = true;
            invalid_reason = !d.is_attached
                                 ? "Requested display is detached from desktop"
                                 : "Requested display has invalid or odd dimensions";
            continue;
        }
        result.found = true;
        result.index = i;
        result.display = d;
        result.used_fallback = false;
        result.reason = id_match ? "Matched display by ID" : "Matched display by friendly name";
        return result;
    }

    result.found = true;
    result.index = fallback_index;
    result.display = displays[fallback_index];
    result.used_fallback = true;
    if (matched_but_invalid) {
        result.reason = invalid_reason + "; fell back to primary eligible display";
    } else {
        result.reason =
            "Requested display not found; fell back to primary eligible display";
    }
    return result;
}

} // namespace ghostdmi::platform::win_cap
