#include "fuzz_common.h"

int main(int argc, char **argv) {
  if (argc != 2)
    return 2;
  return table_fuzz_replay(argv[1], 0U);
}
