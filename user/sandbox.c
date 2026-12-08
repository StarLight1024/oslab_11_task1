// sandbox MASK [PATH] COMMAND [ARGS...]
// Deny the syscalls selected by MASK.  If PATH is not "-", open()
// is additionally restricted to paths beginning with PATH.
#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

int
main(int argc, char *argv[])
{
  int mask;
  int arg;

  if(argc < 3){
    printf("usage: sandbox mask [path|-] command [args...]\n");
    exit(1);
  }
  mask = atoi(argv[1]);

  // The optional path argument is recognized by the fact that
  // argv[2] is not the first token of a command when a path is
  // supplied.  For the simple lab interface, require the path form.
  arg = 2;
  if(argc >= 4){
    if(interpose(mask, argv[2]) < 0){
      printf("sandbox: interpose failed\n");
      exit(1);
    }
    arg = 3;
  } else {
    if(interpose(mask, "-") < 0){
      printf("sandbox: interpose failed\n");
      exit(1);
    }
  }

  exec(argv[arg], &argv[arg]);
  printf("sandbox: exec %s failed\n", argv[arg]);
  exit(1);
}
