#include <gtest/gtest.h>

#include <utility>
#include <vector>

#include "platform/windows/dxgi_display_selector.hpp"

namespace ghostdmi::platform::win_cap {
namespace {

DisplayDescriptor MakeDisplay(std::string id,
                              std::string name,
                              uint32_t w,
                              uint32_t h,
                              bool primary,
                              bool attached = true,
                              uint32_t adapter = 0,
                              uint32_t output = 0) {
    DisplayDescriptor d{};
    d.id = std::move(id);
    d.friendly_name = std::move(name);
    d.width = w;
    d.height = h;
    d.is_primary = primary;
    d.is_attached = attached;
    d.adapter_index = adapter;
    d.output_index = output;
    return d;
}

TEST(DxgiDisplaySelectorTest, EmptyListRejected) {
    const auto res = SelectDisplayTarget({}, "");
    EXPECT_FALSE(res.found);
    EXPECT_FALSE(res.reason.empty());
}

TEST(DxgiDisplaySelectorTest, RejectsInvalidAndOddDimensions) {
    EXPECT_FALSE(HasValidDisplayDimensions(0, 1080));
    EXPECT_FALSE(HasValidDisplayDimensions(14, 14));
    EXPECT_FALSE(HasValidDisplayDimensions(1921, 1080));
    EXPECT_FALSE(HasValidDisplayDimensions(1920, 1079));
    EXPECT_TRUE(HasValidDisplayDimensions(16, 16));
    EXPECT_TRUE(HasValidDisplayDimensions(1920, 1080));

    EXPECT_EQ(AlignEvenDimension(0), 0U);
    EXPECT_EQ(AlignEvenDimension(15), 0U);
    EXPECT_EQ(AlignEvenDimension(16), 16U);
    EXPECT_EQ(AlignEvenDimension(1921), 1920U);

    const std::vector<DisplayDescriptor> displays = {
        MakeDisplay("\\\\.\\DISPLAY1", "Odd Monitor", 1919, 1080, true),
        MakeDisplay("\\\\.\\DISPLAY2", "Tiny Monitor", 12, 12, false),
        MakeDisplay("\\\\.\\DISPLAY3", "Detached", 1920, 1080, false, false),
    };
    const auto res = SelectDisplayTarget(displays, "");
    EXPECT_FALSE(res.found);
}

TEST(DxgiDisplaySelectorTest, EmptyRequestSelectsPrimary) {
    const std::vector<DisplayDescriptor> displays = {
        MakeDisplay("\\\\.\\DISPLAY2", "Secondary", 2560, 1440, false, true, 0, 1),
        MakeDisplay("\\\\.\\DISPLAY1", "Primary Gaming", 1920, 1080, true, true, 0, 0),
    };
    const auto res = SelectDisplayTarget(displays, "");
    ASSERT_TRUE(res.found);
    EXPECT_FALSE(res.used_fallback);
    EXPECT_EQ(res.index, 1U);
    EXPECT_EQ(res.display.id, "\\\\.\\DISPLAY1");
}

TEST(DxgiDisplaySelectorTest, MatchesByIdAndFriendlyNameCaseInsensitive) {
    const std::vector<DisplayDescriptor> displays = {
        MakeDisplay("\\\\.\\DISPLAY1", "Primary Desk", 1920, 1080, true, true, 0, 0),
        MakeDisplay("\\\\.\\DISPLAY2", "LG TV Second", 1920, 1080, false, true, 1, 0),
    };

    const auto by_id = SelectDisplayTarget(displays, "\\\\.\\display2");
    ASSERT_TRUE(by_id.found);
    EXPECT_FALSE(by_id.used_fallback);
    EXPECT_EQ(by_id.index, 1U);
    EXPECT_EQ(by_id.display.adapter_index, 1U);

    const auto by_name = SelectDisplayTarget(displays, "lg tv second");
    ASSERT_TRUE(by_name.found);
    EXPECT_FALSE(by_name.used_fallback);
    EXPECT_EQ(by_name.index, 1U);
}

TEST(DxgiDisplaySelectorTest, MissingOrInvalidTargetFallsBackToPrimary) {
    const std::vector<DisplayDescriptor> displays = {
        MakeDisplay("\\\\.\\DISPLAY1", "Primary", 1920, 1080, true, true, 0, 0),
        MakeDisplay("\\\\.\\DISPLAY2", "Detached", 1920, 1080, false, false, 0, 1),
        MakeDisplay("\\\\.\\DISPLAY3", "OddSize", 1365, 768, false, true, 0, 2),
    };

    const auto missing = SelectDisplayTarget(displays, "\\\\.\\DISPLAY99");
    ASSERT_TRUE(missing.found);
    EXPECT_TRUE(missing.used_fallback);
    EXPECT_EQ(missing.display.id, "\\\\.\\DISPLAY1");

    const auto detached = SelectDisplayTarget(displays, "\\\\.\\DISPLAY2");
    ASSERT_TRUE(detached.found);
    EXPECT_TRUE(detached.used_fallback);
    EXPECT_EQ(detached.display.id, "\\\\.\\DISPLAY1");

    const auto odd = SelectDisplayTarget(displays, "OddSize");
    ASSERT_TRUE(odd.found);
    EXPECT_TRUE(odd.used_fallback);
    EXPECT_EQ(odd.display.id, "\\\\.\\DISPLAY1");
}

TEST(DxgiDisplaySelectorTest, FallsBackToFirstValidWhenNoneMarkedPrimary) {
    const std::vector<DisplayDescriptor> displays = {
        MakeDisplay("\\\\.\\DISPLAY1", "Invalid", 1919, 1080, false, true, 0, 0),
        MakeDisplay("\\\\.\\DISPLAY2", "Valid", 1280, 720, false, true, 0, 1),
    };
    const auto res = SelectDisplayTarget(displays, "");
    ASSERT_TRUE(res.found);
    EXPECT_FALSE(res.used_fallback);
    EXPECT_EQ(res.display.id, "\\\\.\\DISPLAY2");
}

} // namespace
} // namespace ghostdmi::platform::win_cap
