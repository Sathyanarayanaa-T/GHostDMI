#include <gtest/gtest.h>

#include "platform/linux/firewall_manager.hpp"

namespace ghostdmi::platform::linux_cap {

TEST(FirewallManagerTest, ClassifiesRfc1918CidrsStrictly) {
    EXPECT_TRUE(IsRfc1918Cidr("192.168.1.0/24"));
    EXPECT_TRUE(IsRfc1918Cidr("10.20.30.0/24"));
    EXPECT_TRUE(IsRfc1918Cidr("172.16.0.0/16"));
    EXPECT_TRUE(IsRfc1918Cidr("172.31.255.0/24"));

    EXPECT_FALSE(IsRfc1918Cidr("172.15.0.0/16"));
    EXPECT_FALSE(IsRfc1918Cidr("0.0.0.0/0"));
    EXPECT_FALSE(IsRfc1918Cidr("192.168.1.5/24")); // non-canonical host bits
    EXPECT_FALSE(IsRfc1918Cidr("invalid"));
}

TEST(FirewallManagerTest, ParsesIpRouteSubnetsAndSkipsVirtualIfaces) {
    const std::string route =
        "10.0.0.0/24 dev wlan0 proto kernel scope link src 10.0.0.42 metric 600\n"
        "172.15.0.0/16 dev wlan1 proto kernel scope link src 172.15.1.10\n"
        "172.17.0.0/16 dev docker0 proto kernel scope link src 172.17.0.1 linkdown\n"
        "192.168.122.0/24 dev virbr0 proto kernel scope link src 192.168.122.1\n"
        "10.0.0.0/24 dev wlan0 proto kernel scope link src 10.0.0.42\n"
        "198.0.0.0/8 dev eth0 proto kernel scope link src 198.0.1.2\n";

    const auto subnets = ParseIpRouteSubnets(route);
    ASSERT_EQ(subnets.size(), 3U);

    EXPECT_EQ(subnets[0].cidr, "10.0.0.0/24");
    EXPECT_EQ(subnets[0].iface, "wlan0");
    EXPECT_TRUE(subnets[0].is_rfc1918);
    EXPECT_FALSE(subnets[0].allowed_with_opt_in);

    EXPECT_EQ(subnets[1].cidr, "172.15.0.0/16");
    EXPECT_EQ(subnets[1].iface, "wlan1");
    EXPECT_FALSE(subnets[1].is_rfc1918);
    EXPECT_TRUE(subnets[1].allowed_with_opt_in);

    // /8 non-RFC1918 must NOT be marked allowed_with_opt_in.
    EXPECT_EQ(subnets[2].cidr, "198.0.0.0/8");
    EXPECT_FALSE(subnets[2].is_rfc1918);
    EXPECT_FALSE(subnets[2].allowed_with_opt_in);
}

TEST(FirewallManagerTest, BuildsSafeManualCommands) {
    const std::string up = BuildManualFirewallCommand(
        "scripts/linux/ghostdmi-firewall.sh", "up", 8080, 8443, 50000, 50031, true);
    EXPECT_NE(up.find("sudo scripts/linux/ghostdmi-firewall.sh up"), std::string::npos);
    EXPECT_NE(up.find("--allow-non-rfc1918"), std::string::npos);
    EXPECT_NE(up.find("--http-port 8080"), std::string::npos);
    EXPECT_NE(up.find("--https-port 8443"), std::string::npos);
    EXPECT_NE(up.find("--udp-range 50000:50031"), std::string::npos);

    const std::string down = BuildManualFirewallCommand(
        "scripts/linux/ghostdmi-firewall.sh", "down", 0, 0, 0, 0, false);
    EXPECT_EQ(down, "sudo scripts/linux/ghostdmi-firewall.sh down");
}

} // namespace ghostdmi::platform::linux_cap
