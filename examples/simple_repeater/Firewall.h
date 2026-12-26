#pragma once
// Forwarding firewall for the repeater.
//
// Rules only decide whether THIS repeater retransmits a packet. Packets are
// still received, decoded, logged and uplinked (observer) as before.
//
// Core logic has no Arduino dependencies so it can be unit-tested on a PC.

#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#define FW_MAX_RULES     16
#define FW_MAX_BUCKETS   48
#define FW_SEEN_SLOTS    16
#define FW_ANY           0xFF

#define FW_ROUTE_ANY     0
#define FW_ROUTE_FLOOD   1
#define FW_ROUTE_DIRECT  2

#define FW_ACT_DROP      0
#define FW_ACT_LIMIT     1

struct FwRule {
  uint8_t  used;
  uint8_t  type;        // payload type 0..15, or FW_ANY
  uint8_t  route;       // FW_ROUTE_*
  uint8_t  has_src;
  uint8_t  src;         // 1-byte source hash (REQ, RESPONSE, TXT_MSG, PATH, ADVERT)
  uint8_t  via_len;     // 0 = any; 1..3 bytes of a repeater hash that must appear in the path
  uint8_t  via[3];
  uint8_t  action;      // FW_ACT_*
  uint16_t limit_secs;  // LIMIT: airtime budget per source, in seconds
  uint16_t window_min;  // LIMIT: window length, in minutes
  uint32_t expires;     // epoch seconds (RTC), 0 = never
  uint32_t hits;        // packets this rule stopped
};

// What the firewall needs to know about a packet (filled by the repeater).
struct FwPacketInfo {
  uint8_t  type;
  uint8_t  route;       // FW_ROUTE_FLOOD or FW_ROUTE_DIRECT
  uint8_t  has_src;
  uint8_t  src;
  const uint8_t* path;
  uint8_t  path_hash_size;
  uint8_t  path_count;
  uint32_t airtime_ms;
  uint32_t pkt_hash;    // first 4 bytes of the packet hash (to charge duplicates once)
};

class Firewall {
public:
  FwRule   rules[FW_MAX_RULES];
  uint8_t  enabled;
  uint32_t total_dropped, total_limited;

  Firewall() { reset(); }

  void reset() {
    memset(rules, 0, sizeof(rules));
    memset(buckets, 0, sizeof(buckets));
    memset(seen, 0, sizeof(seen));
    enabled = 1;
    total_dropped = total_limited = 0;
    seen_next = 0;
  }

  // now_ms: monotonic milliseconds; now_epoch: RTC seconds (for rule expiry)
  bool allow(const FwPacketInfo& p, uint32_t now_ms, uint32_t now_epoch) {
    if (!enabled) return true;
    expire(now_epoch);
    for (int i = 0; i < FW_MAX_RULES; i++) {
      FwRule& r = rules[i];
      if (!r.used || !matches(r, p)) continue;
      if (r.action == FW_ACT_DROP) {
        r.hits++; total_dropped++;
        return false;
      }
      // LIMIT: per (rule, source) airtime budget in a fixed window.
      // Packets without a visible source (group messages, ANON_REQ, TRACE...) are never
      // limited: they would all share one budget and throttle everyone. Use drop for those.
      if (!p.has_src) continue;
      uint16_t key = p.src;
      Bucket* b = bucket(i, key, now_ms);
      uint32_t window_ms = (uint32_t)(r.window_min ? r.window_min : 1) * 60000UL;
      if ((uint32_t)(now_ms - b->start_ms) >= window_ms) { b->start_ms = now_ms; b->used_ms = 0; }
      if (alreadyCharged(p.pkt_hash)) {
        if (b->used_ms > (uint32_t)r.limit_secs * 1000UL) { r.hits++; total_limited++; return false; }
        continue;
      }
      if (b->used_ms + p.airtime_ms > (uint32_t)r.limit_secs * 1000UL) {
        r.hits++; total_limited++;
        return false;
      }
      b->used_ms += p.airtime_ms;
      markCharged(p.pkt_hash);
    }
    return true;
  }

  // ---- rule management -------------------------------------------------
  int count() const { int n = 0; for (int i = 0; i < FW_MAX_RULES; i++) if (rules[i].used) n++; return n; }

  // Parses "type=req route=flood src=f0 via=5c1d drop|limit=5/10 ttl=24h".
  // Returns the new rule number (1-based) or a negative error; err gets a message.
  int add(const char* spec, uint32_t now_epoch, char* err, int errlen) {
    FwRule r; memset(&r, 0, sizeof(r));
    r.used = 1; r.type = FW_ANY; r.route = FW_ROUTE_ANY; r.action = 0xFF;
    char buf[128];
    strncpy(buf, spec, sizeof(buf) - 1); buf[sizeof(buf) - 1] = 0;
    char* save = NULL;
    for (char* t = strtok_r(buf, " ", &save); t; t = strtok_r(NULL, " ", &save)) {
      if (strncmp(t, "type=", 5) == 0) {
        int v = parseType(t + 5);
        if (v < 0) { snprintf(err, errlen, "Err - bad type"); return -1; }
        r.type = (uint8_t)v;
      } else if (strncmp(t, "route=", 6) == 0) {
        const char* v = t + 6;
        if (strcmp(v, "flood") == 0) r.route = FW_ROUTE_FLOOD;
        else if (strcmp(v, "direct") == 0) r.route = FW_ROUTE_DIRECT;
        else if (strcmp(v, "any") == 0) r.route = FW_ROUTE_ANY;
        else { snprintf(err, errlen, "Err - bad route"); return -1; }
      } else if (strncmp(t, "src=", 4) == 0) {
        uint8_t b[1];
        if (strlen(t + 4) != 2 || !hex(t + 4, b, 1)) { snprintf(err, errlen, "Err - src is 1 byte hex"); return -1; }
        r.has_src = 1; r.src = b[0];
      } else if (strncmp(t, "via=", 4) == 0) {
        int n = strlen(t + 4);
        if (n < 2 || n > 6 || (n & 1) || !hex(t + 4, r.via, n / 2)) { snprintf(err, errlen, "Err - via is 1-3 bytes hex"); return -1; }
        r.via_len = n / 2;
      } else if (strcmp(t, "drop") == 0) {
        r.action = FW_ACT_DROP;
      } else if (strncmp(t, "limit=", 6) == 0) {
        int s = 0, m = 0;
        if (sscanf(t + 6, "%d/%d", &s, &m) != 2 || s <= 0 || s > 3600 || m <= 0 || m > 1440) {
          snprintf(err, errlen, "Err - limit=<secs>/<mins>"); return -1;
        }
        r.action = FW_ACT_LIMIT; r.limit_secs = s; r.window_min = m;
      } else if (strncmp(t, "ttl=", 4) == 0) {
        long secs = parseDuration(t + 4);
        if (secs <= 0) { snprintf(err, errlen, "Err - ttl like 90m, 24h, 7d"); return -1; }
        r.expires = now_epoch + (uint32_t)secs;
      } else {
        snprintf(err, errlen, "Err - unknown '%s'", t); return -1;
      }
    }
    if (r.action == 0xFF) { snprintf(err, errlen, "Err - need drop or limit=s/m"); return -1; }
    if (r.type == FW_ANY && !r.has_src && !r.via_len && r.action == FW_ACT_DROP) {
      snprintf(err, errlen, "Err - refusing to drop everything"); return -1;
    }
    for (int i = 0; i < FW_MAX_RULES; i++) {
      if (!rules[i].used) { rules[i] = r; clearBuckets(i); return i + 1; }
    }
    snprintf(err, errlen, "Err - rule table full"); return -2;
  }

  bool del(int num) {
    if (num < 1 || num > FW_MAX_RULES || !rules[num - 1].used) return false;
    memset(&rules[num - 1], 0, sizeof(FwRule));
    clearBuckets(num - 1);
    return true;
  }

  void clear() { memset(rules, 0, sizeof(rules)); memset(buckets, 0, sizeof(buckets)); }

  // One-line description of rule num (1-based).
  void describe(int num, char* out, int outlen, uint32_t now_epoch) const {
    const FwRule& r = rules[num - 1];
    char via[8] = "";
    for (int k = 0; k < r.via_len; k++) snprintf(&via[k * 2], 3, "%02x", r.via[k]);
    char act[20];
    if (r.action == FW_ACT_DROP) strcpy(act, "drop"); else snprintf(act, sizeof(act), "limit=%u/%u", r.limit_secs, r.window_min);
    char ttl[16] = "";
    if (r.expires) {
      long left = (long)r.expires - (long)now_epoch;
      snprintf(ttl, sizeof(ttl), " ttl=%ldm", left > 0 ? (left + 59) / 60 : 0);
    }
    char src[8] = "";
    if (r.has_src) snprintf(src, sizeof(src), " src=%02x", r.src);
    char vias[12] = "";
    if (r.via_len) snprintf(vias, sizeof(vias), " via=%s", via);
    snprintf(out, outlen, "%d: type=%s route=%s%s%s %s%s hits=%lu", num, typeName(r.type),
             r.route == FW_ROUTE_FLOOD ? "flood" : r.route == FW_ROUTE_DIRECT ? "direct" : "any",
             src, vias, act, ttl, (unsigned long)r.hits);
  }

  static const char* typeName(uint8_t t) {
    static const char* names[16] = {"req","response","txt","ack","advert","grp_txt","grp_data","anon_req",
                                    "path","trace","multipart","control","t12","t13","t14","raw"};
    return t == FW_ANY ? "any" : (t < 16 ? names[t] : "?");
  }

private:
  struct Bucket { uint8_t used; uint8_t rule; uint16_t key; uint32_t start_ms, used_ms, last_ms; };
  Bucket   buckets[FW_MAX_BUCKETS];
  uint32_t seen[FW_SEEN_SLOTS];
  uint8_t  seen_next;

  bool matches(const FwRule& r, const FwPacketInfo& p) const {
    if (r.type != FW_ANY && r.type != p.type) return false;
    if (r.route != FW_ROUTE_ANY && r.route != p.route) return false;
    if (r.has_src && (!p.has_src || p.src != r.src)) return false;
    if (r.via_len) {
      bool found = false;
      uint8_t n = r.via_len < p.path_hash_size ? r.via_len : p.path_hash_size;
      for (int k = 0; k < p.path_count && !found; k++) {
        if (memcmp(&p.path[k * p.path_hash_size], r.via, n) == 0) found = true;
      }
      if (!found) return false;
    }
    return true;
  }

  void expire(uint32_t now_epoch) {
    for (int i = 0; i < FW_MAX_RULES; i++) {
      if (rules[i].used && rules[i].expires && now_epoch >= rules[i].expires) {
        memset(&rules[i], 0, sizeof(FwRule)); clearBuckets(i);
      }
    }
  }

  Bucket* bucket(int rule, uint16_t key, uint32_t now_ms) {
    Bucket* oldest = &buckets[0];
    for (int i = 0; i < FW_MAX_BUCKETS; i++) {
      Bucket* b = &buckets[i];
      if (b->used && b->rule == rule && b->key == key) { b->last_ms = now_ms; return b; }
      if (!b->used) { oldest = b; break; }
      if ((int32_t)(b->last_ms - oldest->last_ms) < 0) oldest = b;
    }
    oldest->used = 1; oldest->rule = rule; oldest->key = key;
    oldest->start_ms = now_ms; oldest->used_ms = 0; oldest->last_ms = now_ms;
    return oldest;
  }

  void clearBuckets(int rule) {
    for (int i = 0; i < FW_MAX_BUCKETS; i++) if (buckets[i].used && buckets[i].rule == rule) buckets[i].used = 0;
  }

  bool alreadyCharged(uint32_t h) const {
    if (!h) return false;
    for (int i = 0; i < FW_SEEN_SLOTS; i++) if (seen[i] == h) return true;
    return false;
  }
  void markCharged(uint32_t h) { if (h) { seen[seen_next] = h; seen_next = (seen_next + 1) % FW_SEEN_SLOTS; } }

  static int parseType(const char* s) {
    if (strcmp(s, "any") == 0) return FW_ANY;
    if (strcmp(s, "txt_msg") == 0 || strcmp(s, "dm") == 0) return 2;
    if (strcmp(s, "raw_custom") == 0) return 15;
    for (int t = 0; t < 16; t++) if (strcmp(s, typeName(t)) == 0) return t;
    char* end; long v = strtol(s, &end, 0);
    return (*s && *end == 0 && v >= 0 && v < 16) ? (int)v : -1;
  }

  static long parseDuration(const char* s) {
    char* end; long v = strtol(s, &end, 10);
    if (v <= 0) return -1;
    if (*end == 0 || strcmp(end, "s") == 0) return v;
    if (strcmp(end, "m") == 0) return v * 60;
    if (strcmp(end, "h") == 0) return v * 3600;
    if (strcmp(end, "d") == 0) return v * 86400;
    return -1;
  }

  static bool hex(const char* s, uint8_t* out, int n) {
    for (int i = 0; i < n; i++) {
      unsigned v;
      char tmp[3] = { s[i * 2], s[i * 2 + 1], 0 };
      char* end; v = strtoul(tmp, &end, 16);
      if (*end) return false;
      out[i] = (uint8_t)v;
    }
    return true;
  }
};
