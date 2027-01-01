#include <gtest/gtest.h>

#include "net/control_protocol.hpp"

namespace ghostdmi::net {

TEST(ControlProtocolTest, ValidatesDefaultConfig) {
    ControlStreamConfig cfg;
    const auto res = ValidateControlConfig(cfg);
    EXPECT_TRUE(res.ok()) << res.error_message;
    EXPECT_EQ(res.config.profile, "auto");
    EXPECT_EQ(res.config.bind_address, "0.0.0.0");
}

TEST(ControlProtocolTest, RejectsInvalidCombinationsWithPlainLanguageErrors) {
    {
        ControlStreamConfig cfg;
        cfg.enable_http = false;
        cfg.enable_tls = false;
        const auto res = ValidateControlConfig(cfg);
        EXPECT_FALSE(res.ok());
        EXPECT_EQ(res.error_field, "enable_http");
    }
    {
        ControlStreamConfig cfg;
        cfg.http_port = 9000;
        cfg.https_port = 9000;
        const auto res = ValidateControlConfig(cfg);
        EXPECT_FALSE(res.ok());
        EXPECT_EQ(res.error_field, "https_port");
    }
    {
        ControlStreamConfig cfg;
        cfg.rtc_port_begin = 50050;
        cfg.rtc_port_end = 50010;
        const auto res = ValidateControlConfig(cfg);
        EXPECT_FALSE(res.ok());
        EXPECT_EQ(res.error_field, "rtc_port_end");
    }
    {
        ControlStreamConfig cfg;
        cfg.width = 1921; // odd dimension invalid for H.264 NV12
        const auto res = ValidateControlConfig(cfg);
        EXPECT_FALSE(res.ok());
        EXPECT_EQ(res.error_field, "width");
    }
    {
        ControlStreamConfig cfg;
        cfg.bitrate_kbps = 100;
        const auto res = ValidateControlConfig(cfg);
        EXPECT_FALSE(res.ok());
        EXPECT_EQ(res.error_field, "bitrate_kbps");
    }
    {
        ControlStreamConfig cfg;
        cfg.bind_address = "not-an-ip";
        const auto res = ValidateControlConfig(cfg);
        EXPECT_FALSE(res.ok());
        EXPECT_EQ(res.error_field, "bind_address");
    }
}

TEST(ControlProtocolTest, AppliesPartialJsonPatchAndRejectsUnknownKey) {
    ControlStreamConfig base;
    const auto ok_res = ApplyControlConfigJsonPatch(
        base,
        R"({"synthetic":true,"no_audio":true,"bitrate_kbps":12000,"display_id":"\\\\.\\DISPLAY2","profile":"64002a"})");
    ASSERT_TRUE(ok_res.ok()) << ok_res.error_message;
    EXPECT_TRUE(ok_res.config.synthetic);
    EXPECT_TRUE(ok_res.config.no_audio);
    EXPECT_EQ(ok_res.config.bitrate_kbps, 12000U);
    EXPECT_EQ(ok_res.config.display_id, R"(\\.\DISPLAY2)");
    EXPECT_EQ(ok_res.config.profile, "64002a");
    EXPECT_EQ(ok_res.config.fps, 60U);

    const auto bad_key = ApplyControlConfigJsonPatch(base, R"({"unknown_flag":true})");
    EXPECT_FALSE(bad_key.ok());
    EXPECT_EQ(bad_key.error_field, "unknown_flag");

    const auto bad_type = ApplyControlConfigJsonPatch(base, R"({"fps":"sixty"})");
    EXPECT_FALSE(bad_type.ok());
    EXPECT_EQ(bad_type.error_field, "fps");

    const auto bad_float = ApplyControlConfigJsonPatch(base, R"({"fps":59.94})");
    EXPECT_FALSE(bad_float.ok());
    EXPECT_EQ(bad_float.error_field, "fps");
}

TEST(ControlProtocolTest, EscapesAndInjectsCsrfToken) {
    const std::string html = R"(<meta name="ghostdmi-csrf" content="__GHOSTDMI_CSRF_TOKEN__">)";
    EXPECT_EQ(InjectCsrfToken(html, "abc123"), R"(<meta name="ghostdmi-csrf" content="abc123">)");

    ControlStatusSnapshot snap;
    snap.state = "waiting_for_viewer";
    snap.platform = "windows";
    snap.config.display_id = R"(\\.\DISPLAY1)";
    const std::string js = SerializeControlStatusJson(snap);
    EXPECT_NE(js.find(R"("state":"waiting_for_viewer")"), std::string::npos);
    EXPECT_NE(js.find(R"("display_id":"\\\\.\\DISPLAY1")"), std::string::npos);
}

} // namespace ghostdmi::net
