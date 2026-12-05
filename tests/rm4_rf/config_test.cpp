#include <cstdio>
#include <cstdlib>
#include "../../components/rm4_rf/rm4_rf_config.h"
using namespace esphome::rm4_rf;
int main(int argc, char **argv) {
  // args: T|R freq ...  -> prints "<T|R> <freq> <ch> <hex config>"
  for (int i = 1; i + 1 < argc; i += 2) {
    bool tx = argv[i][0] == 'T';
    float f = strtof(argv[i + 1], nullptr);
    uint8_t pl[CONFIG_SIZE], ch;
    if (!build_config(f, tx, pl, &ch)) { printf("%c %s reject\n", argv[i][0], argv[i + 1]); continue; }
    printf("%c %s %u ", argv[i][0], argv[i + 1], ch);
    for (unsigned j = 0; j < CONFIG_SIZE; j++) printf("%02x", pl[j]);
    printf("\n");
  }
}
