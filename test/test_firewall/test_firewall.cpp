// Host-side tests for the repeater forwarding firewall.
#include <gtest/gtest.h>
#include "../../examples/simple_repeater/Firewall.h"

static FwPacketInfo pkt(uint8_t type, uint8_t route, int src, uint32_t air, uint32_t hash,
                        const uint8_t* path = NULL, uint8_t n = 0, uint8_t sz = 1) {
  FwPacketInfo p; memset(&p, 0, sizeof(p));
  p.type = type; p.route = route; p.airtime_ms = air; p.pkt_hash = hash;
  if (src >= 0) { p.has_src = 1; p.src = (uint8_t)src; }
  p.path = path; p.path_count = n; p.path_hash_size = sz;
  return p;
}

static const uint32_t t = 1000, now = 1766300000;

// empty firewall allows everything
TEST(Firewall, EmptyFirewallAllowsEverything) {
  Firewall fw;
  EXPECT_TRUE(fw.allow(pkt(0, FW_ROUTE_FLOOD, 0xf0, 500, 1), t, now));
}

// drop GRP_DATA in flood only
TEST(Firewall, DropsGroupDataInFloodOnly) {
  char err[64];
  Firewall fw;
  EXPECT_TRUE(fw.add("type=grp_data route=flood drop", now, err, 64) == 1);
  EXPECT_TRUE(!fw.allow(pkt(6, FW_ROUTE_FLOOD, -1, 1700, 2), t, now));
  EXPECT_TRUE(fw.allow(pkt(6, FW_ROUTE_DIRECT, -1, 1700, 3), t, now));
  EXPECT_TRUE(fw.allow(pkt(5, FW_ROUTE_FLOOD, -1, 900, 4), t, now));   // GRP_TXT still passes
  EXPECT_TRUE(fw.total_dropped == 1);
}

// per-source airtime limit: 5 s per 10 min for REQ flood
TEST(Firewall, LimitsAirtimePerSource) {
  char err[64];
  Firewall fw;
  EXPECT_TRUE(fw.add("type=req route=flood limit=5/10", now, err, 64) == 1);
  uint32_t h = 100;
  int passed = 0;
  for (int i = 0; i < 20; i++) if (fw.allow(pkt(0, FW_ROUTE_FLOOD, 0xf0, 600, h++), t + i * 1000, now)) passed++;
  EXPECT_TRUE(passed == 8);                       // 8 x 0.6 s = 4.8 s fits, the 9th would pass 5 s
  EXPECT_TRUE(fw.allow(pkt(0, FW_ROUTE_FLOOD, 0x12, 600, h++), t + 30000, now));   // other source unaffected
  EXPECT_TRUE(fw.allow(pkt(0, FW_ROUTE_FLOOD, 0xf0, 600, h++), t + 11 * 60000, now)); // new window
}

// duplicate of an already charged packet is not charged twice
TEST(Firewall, DuplicateIsChargedOnce) {
  char err[64];
  Firewall fw;
  fw.add("type=txt limit=2/10", now, err, 64);
  EXPECT_TRUE(fw.allow(pkt(2, FW_ROUTE_FLOOD, 0xaa, 1500, 77), t, now));
  EXPECT_TRUE(fw.allow(pkt(2, FW_ROUTE_FLOOD, 0xaa, 1500, 77), t + 10, now));  // same hash again
  EXPECT_TRUE(!fw.allow(pkt(2, FW_ROUTE_FLOOD, 0xaa, 1500, 78), t + 20, now)); // 3.0 s > 2 s
}

// limits never touch packets without a source (group traffic): use drop for those
TEST(Firewall, LimitIgnoresPacketsWithoutSource) {
  char err[64];
  Firewall fw;
  fw.add("type=any route=flood limit=5/10", now, err, 64);
  int passed = 0;
  for (int i = 0; i < 8; i++) if (fw.allow(pkt(6, FW_ROUTE_FLOOD, -1, 1700, 500 + i), t + i * 2000, now)) passed++;
  EXPECT_TRUE(passed == 8);
}

// private voice burst: 8 x 1.7 s TXT_MSG from one source, limit 5 s / 10 min
TEST(Firewall, LimitsPrivateVoiceBurst) {
  char err[64];
  Firewall fw;
  fw.add("type=txt limit=5/10", now, err, 64);
  int passed = 0;
  for (int i = 0; i < 8; i++) if (fw.allow(pkt(2, FW_ROUTE_DIRECT, 0x3c, 1700, 600 + i), t + i * 2000, now)) passed++;
  EXPECT_TRUE(passed == 2);
  EXPECT_TRUE(fw.allow(pkt(2, FW_ROUTE_DIRECT, 0x77, 400, 700), t + 20000, now));   // someone else's text passes
}

// via= matches a repeater in the path (2-byte hashes)
TEST(Firewall, ViaMatchesRepeaterInPath) {
  char err[64];
  Firewall fw;
  EXPECT_TRUE(fw.add("via=5c1d drop", now, err, 64) == 1);
  uint8_t p1[] = {0x11, 0x22, 0x5c, 0x1d};
  uint8_t p2[] = {0x11, 0x22, 0x5c, 0x1e};
  EXPECT_TRUE(!fw.allow(pkt(5, FW_ROUTE_FLOOD, -1, 900, 9, p1, 2, 2), t, now));
  EXPECT_TRUE(fw.allow(pkt(5, FW_ROUTE_FLOOD, -1, 900, 10, p2, 2, 2), t, now));
  uint8_t p3[] = {0x33, 0x5c};               // 1-byte path: compares only the first byte
  EXPECT_TRUE(!fw.allow(pkt(5, FW_ROUTE_FLOOD, -1, 900, 11, p3, 2, 1), t, now));
}

// src= only matches packets that carry a source
TEST(Firewall, SrcMatchesOnlyVisibleSource) {
  char err[64];
  Firewall fw;
  fw.add("src=f0 drop", now, err, 64);
  EXPECT_TRUE(!fw.allow(pkt(0, FW_ROUTE_FLOOD, 0xf0, 300, 1), t, now));
  EXPECT_TRUE(fw.allow(pkt(5, FW_ROUTE_FLOOD, -1, 300, 2), t, now));
}

// ttl expiry
TEST(Firewall, RuleExpires) {
  char err[64];
  Firewall fw;
  fw.add("type=req drop ttl=1h", now, err, 64);
  EXPECT_TRUE(!fw.allow(pkt(0, FW_ROUTE_FLOOD, 1, 300, 1), t, now + 3599));
  EXPECT_TRUE(fw.allow(pkt(0, FW_ROUTE_FLOOD, 1, 300, 2), t, now + 3600));
  EXPECT_TRUE(fw.count() == 0);
}

// parser errors and safety
TEST(Firewall, RejectsBadRulesAndFullTable) {
  char err[64];
  Firewall fw;
  EXPECT_TRUE(fw.add("drop", now, err, 64) < 0);                 // refuse to drop everything
  EXPECT_TRUE(fw.add("type=req", now, err, 64) < 0);             // no action
  EXPECT_TRUE(fw.add("type=foo drop", now, err, 64) < 0);
  EXPECT_TRUE(fw.add("src=f drop", now, err, 64) < 0);
  EXPECT_TRUE(fw.add("via=1 drop", now, err, 64) < 0);
  EXPECT_TRUE(fw.add("type=req limit=0/10", now, err, 64) < 0);
  EXPECT_TRUE(fw.add("type=req ttl=5x drop", now, err, 64) < 0);
  for (int i = 0; i < FW_MAX_RULES; i++) EXPECT_TRUE(fw.add("type=req drop", now, err, 64) == i + 1);
  EXPECT_TRUE(fw.add("type=req drop", now, err, 64) == -2);
  EXPECT_TRUE(fw.del(3) && !fw.del(3) && fw.count() == FW_MAX_RULES - 1);
}

// describe
TEST(Firewall, DescribesRule) {
  char err[64];
  char line[160];
  Firewall fw;
  fw.add("type=grp_data route=flood src=f0 via=5c1d limit=5/10 ttl=24h", now, err, 64);
  fw.describe(1, line, sizeof(line), now);
  EXPECT_TRUE(strstr(line, "type=grp_data route=flood src=f0 via=5c1d limit=5/10 ttl=1440m") != NULL);
}

int main(int argc, char **argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
