#include <cstdio>
#include <string>
#include "../../components/rm4_rf/rm4_rf_config.h"
using namespace esphome::rm4_rf;
static int hv(char c) { return c <= '9' ? c - '0' : (c | 32) - 'a' + 10; }
int main(int argc, char **argv) {
  for (int a = 1; a < argc; a++) {
    std::string h = argv[a]; std::vector<uint8_t> d;
    for (size_t i = 0; i + 1 < h.size(); i += 2) d.push_back(hv(h[i]) << 4 | hv(h[i + 1]));
    float f; uint32_t rep; std::vector<int32_t> t; uint8_t ty;
    if (!parse_broadlink(d.data(), d.size(), &f, &rep, &t, &ty)) { printf("FAIL\n"); continue; }
    // decode Princeton frames: split at gaps < -5000
    printf("type %02x f %.3f rep %u n %zu keys:", ty, f, rep, t.size());
    std::vector<int32_t> cur;
    for (int32_t x : t) {
      if (x < -5000) {
        if (cur.size() >= 47) { uint32_t k = 0; for (int i = 0; i < 48; i += 2) k = k << 1 | (cur[i] > 600); printf(" %06x", k); }
        cur.clear();
      } else cur.push_back(x);
    }
    printf("  first %d %d %d %d\n", t[0], t[1], t[2], t[3]);
  }
}
