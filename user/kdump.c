// Query kernel data structures: process table and timer state.
#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/sysinfo.h"
#include "user/user.h"

int
main(void)
{
  struct timerinfo ti;

  printf("kdump: process table\n");
  procdump();
  if(timerinfo(&ti) == 0)
    printf("kdump: timer ticks=%d uptime=%ds cpu=%d\n",
           ti.ticks, ti.uptime_sec, ti.cpu);
  printf("kdump: done\n");
  exit(0);
}
