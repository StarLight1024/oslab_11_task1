// Trigger a kernel backtrace through the dedicated trap tool.
#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

int
main(void)
{
  printf("btool: requesting kernel backtrace\n");
  backtrace();
  printf("btool: done\n");
  exit(0);
}
