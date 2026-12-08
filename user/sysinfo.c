// Print the kernel data-structure snapshot published by sysinfo().
#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/sysinfo.h"
#include "user/user.h"

int
main(void)
{
  struct sysinfo si;
  struct cpuinfo ci;
  struct timerinfo ti;

  if(sysinfo(&si) < 0){
    printf("sysinfo: failed\n");
    exit(1);
  }
  printf("sysinfo: freemem=%d pages=%d nproc=%d ticks=%d\n",
         (int)si.freemem, (int)si.nfree_pages, (int)si.nproc,
         (int)si.ticks);

  if(cpuinfo(&ci) < 0){
    printf("cpuinfo: failed\n");
    exit(1);
  }
  printf("cpuinfo: ncpu=%d online=%d", ci.ncpu, ci.online);
  for(int i = 0; i < ci.ncpu; i++)
    printf(" cpu%d_free=%d", i, ci.free_pages[i]);
  printf("\n");

  if(timerinfo(&ti) < 0){
    printf("timerinfo: failed\n");
    exit(1);
  }
  printf("timerinfo: ticks=%d uptime=%ds cpu=%d pid=%d level=%d left=%d runtime=%d\n",
         ti.ticks, ti.uptime_sec, ti.cpu, ti.pid, ti.level,
         ti.ticks_left, ti.runtime_ticks);
  exit(0);
}
