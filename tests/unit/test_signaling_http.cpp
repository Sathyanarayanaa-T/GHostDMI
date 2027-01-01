#include <gtest/gtest.h>

#include "net/signaling_http.hpp"

namespace ghostdmi::net {

TEST(SignalingHttpSecurityTest, ValidatesWebSocketOriginAgainstHost) {
    // Missing Origin allowed for non-browser CLI/test clients.
    EXPECT_TRUE(IsAllowedWebSocketOrigin("", "127.0.0.1:8080"));
    // Exact host+port matches allowed.
    EXPECT_TRUE(IsAllowedWebSocketOrigin("http://127.0.0.1:8080", "127.0.0.1:8080"));
    EXPECT_TRUE(IsAllowedWebSocketOrigin("https://192.168.1.50:8443", "192.168.1.50:8443"));
    EXPECT_TRUE(IsAllowedWebSocketOrigin("HTTP://192.168.1.50:80", "192.168.1.50"));
    EXPECT_TRUE(IsAllowedWebSocketOrigin("https://tv.local:443", "tv.local"));

    // Cross-site / spoofed / null / malformed origins strictly blocked (CSWSH).
    EXPECT_FALSE(IsAllowedWebSocketOrigin("https://evil.example", "192.168.1.50:8443"));
    EXPECT_FALSE(IsAllowedWebSocketOrigin("http://127.0.0.1:9999", "127.0.0.1:8080"));
    EXPECT_FALSE(IsAllowedWebSocketOrigin("null", "127.0.0.1:8080"));
    EXPECT_FALSE(IsAllowedWebSocketOrigin("ftp://127.0.0.1:8080", "127.0.0.1:8080"));
    EXPECT_FALSE(IsAllowedWebSocketOrigin("http://127.0.0.1:8080", ""));
}

TEST(SignalingHttpSecurityTest, ExtractsAndVerifiesPairingToken) {
    const std::string tok = GeneratePairingToken();
    EXPECT_EQ(tok.size(), 12u);

    EXPECT_EQ(ExtractQueryParam("/ws?token=abc123&foo=bar", "token"), "abc123");
    EXPECT_EQ(ExtractQueryParam("/ws?foo=1&token=xyz789#frag", "token"), "xyz789");
    EXPECT_FALSE(ExtractQueryParam("/ws?foo=bar", "token").has_value());

    EXPECT_TRUE(ConstantTimeTokenEquals(tok, tok));
    EXPECT_FALSE(ConstantTimeTokenEquals(tok, "000000000000"));
    EXPECT_FALSE(ConstantTimeTokenEquals(tok, "short"));

    HttpRequestHead head;
    head.target = "/ws?token=" + tok;
    EXPECT_TRUE(IsAuthorizedTokenRequest(head, tok));
    EXPECT_FALSE(IsAuthorizedTokenRequest(head, "deadbeefcafe"));

    head.target = "/ws";
    head.headers["authorization"] = "Bearer " + tok;
    EXPECT_TRUE(IsAuthorizedTokenRequest(head, tok));

    head.headers.clear();
    head.headers["x-ghostdmi-token"] = tok;
    EXPECT_TRUE(IsAuthorizedTokenRequest(head, tok));

    head.headers.clear();
    EXPECT_FALSE(IsAuthorizedTokenRequest(head, tok));
}

} // namespace ghostdmi::net
