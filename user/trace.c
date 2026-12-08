// trace MASK COMMAND [ARGS...]
// Enable syscall tracing for the current process and exec COMMAND.
#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

int
main(int argc, char *argv[])
{
  int mask;

  if(argc < 3){
    printf("usage: trace mask command [args...]\n");
    exit(1);
  }
  mask = atoi(argv[1]);
  if(trace(mask) < 0){
    printf("trace: trace() failed\n");
    exit(1);
  }
  exec(argv[2], &argv[2]);
  printf("trace: exec %s failed\n", argv[2]);
  exit(1);
}
