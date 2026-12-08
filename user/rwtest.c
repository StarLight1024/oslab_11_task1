// Stress the reader-writer tick lock and per-CPU allocator from
// several CPUs at once.
#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/sysinfo.h"
#include "user/user.h"

static void
fail(char *why)
{
  printf("rwtest: %s FAILED\n", why);
  exit(1);
}

int
main(void)
{
  for(int i = 0; i < 6; i++){
    int pid = fork();
    if(pid < 0)
      fail("fork");
    if(pid == 0){
      uint last = 0;
      for(int j = 0; j < 200; j++){
        uint t = uptime();
        if(t < last)
          fail("time went backwards");
        last = t;
        struct sysinfo si;
        if(sysinfo(&si) < 0)
          fail("sysinfo");
        if(si.freemem == 0)
          fail("no memory");
      }
      exit(0);
    }
  }
  for(int i = 0; i < 6; i++){
    int st;
    wait(&st);
    if(st != 0)
      fail("child");
  }
  printf("rwtest: PASS\n");
  exit(0);
}
