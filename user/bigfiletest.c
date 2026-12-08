// Exercise the doubly indirect block map with a file far larger
// than the old 268-block limit.
#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/fcntl.h"
#include "kernel/fs.h"
#include "user/user.h"

#define N 12000

static char buf[BSIZE];

static void
fail(char *why)
{
  printf("bigfiletest: %s FAILED\n", why);
  exit(1);
}

int
main(void)
{
  int fd, n;

  unlink("bigfile");
  fd = open("bigfile", O_CREATE | O_RDWR | O_TRUNC);
  if(fd < 0)
    fail("create");

  for(int i = 0; i < N; i++){
    memset(buf, (i % 251) + 1, BSIZE);
    if(write(fd, buf, BSIZE) != BSIZE)
      fail("write");
  }
  close(fd);

  struct stat st;
  if(stat("bigfile", &st) < 0)
    fail("stat");
  if(st.size != (uint64)N * BSIZE)
    fail("size");

  fd = open("bigfile", O_RDONLY);
  if(fd < 0)
    fail("open");
  for(int i = 0; i < N; i++){
    n = read(fd, buf, BSIZE);
    if(n != BSIZE)
      fail("read size");
    for(int j = 0; j < BSIZE; j++){
      if(buf[j] != (char)((i % 251) + 1))
        fail("data");
    }
  }
  close(fd);
  if(unlink("bigfile") < 0)
    fail("unlink");

  printf("bigfiletest: PASS (%d blocks)\n", N);
  exit(0);
}
