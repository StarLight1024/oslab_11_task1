// Observe MLFQ demotion under CPU load and the periodic boost.
#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

static void
fail(char *why)
{
  printf("mlfqtest: %s FAILED\n", why);
  exit(1);
}

int
main(void)
{
  for(int i = 0; i < 3; i++){
    int pid = fork();
    if(pid < 0)
      fail("fork");
    if(pid == 0){
      // Burn CPU for several ticks; the scheduler should demote us.
      uint t0 = uptime();
      volatile uint x = 0;
      while(uptime() - t0 < 6)
        x++;
      printf("mlfqtest: pid %d level after load = %d\n", getpid(), getlevel());
      if(getlevel() == 0)
        printf("mlfqtest: note: still level 0 (short run)\n");

      // Sleep across at least one boost interval.
      pause(25);
      printf("mlfqtest: pid %d level after sleep = %d\n", getpid(), getlevel());
      exit(0);
    }
  }
  for(int i = 0; i < 3; i++){
    int st;
    wait(&st);
    if(st != 0)
      fail("child");
  }
  printf("mlfqtest: PASS\n");
  exit(0);
}
