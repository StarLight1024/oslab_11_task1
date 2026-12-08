// Integrated system-call test suite for final task 1:
// clock, process management, synchronization/mutual exclusion,
// IPC, and directory/file metadata.
#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/fcntl.h"
#include "kernel/fs.h"
#include "user/user.h"

static void
fail(char *what)
{
  printf("systest: %s FAILED\n", what);
  exit(1);
}

static void
test_clock(void)
{
  uint t0 = uptime();
  if(pause(3) < 0)
    fail("pause");
  uint t1 = uptime();
  if(t1 - t0 < 2)
    fail("clock did not advance");
  printf("systest: clock OK (%d -> %d)\n", t0, t1);
}

static void
test_process(void)
{
  int pid = fork();
  if(pid < 0)
    fail("fork");
  if(pid == 0){
    if(ugetpid() != getpid())
      fail("ugetpid");
    exit(42);
  }
  int st = 0;
  if(wait(&st) != pid || st != 42)
    fail("wait/status");
  if(getpid() <= 0)
    fail("getpid");
  printf("systest: process OK\n");
}

// A pipe is used both for IPC and as a semaphore token.  Four
// processes take the token, read-modify-write a file, and release it.
static void
test_sync_ipc(void)
{
  int p[2];
  if(pipe(p) < 0)
    fail("pipe");

  unlink("systest-counter");
  int fd = open("systest-counter", O_CREATE | O_RDWR | O_TRUNC);
  if(fd < 0)
    fail("counter create");
  char zero = 0;
  write(fd, &zero, 1);
  close(fd);

  // Fill the semaphore with one token.
  char tok = 'x';
  write(p[1], &tok, 1);

  for(int i = 0; i < 4; i++){
    int pid = fork();
    if(pid < 0)
      fail("fork");
    if(pid == 0){
      for(int j = 0; j < 3; j++){
        char c;
        if(read(p[0], &c, 1) != 1)
          fail("token read");
        int f = open("systest-counter", O_RDWR);
        if(f < 0)
          fail("counter open");
        char v;
        if(read(f, &v, 1) != 1)
          fail("counter read");
        v++;
        close(f);
        f = open("systest-counter", O_RDWR | O_TRUNC);
        if(f < 0)
          fail("counter rewrite");
        write(f, &v, 1);
        close(f);
        if(write(p[1], &tok, 1) != 1)
          fail("token write");
      }
      exit(0);
    }
  }
  for(int i = 0; i < 4; i++){
    int st;
    wait(&st);
    if(st != 0)
      fail("worker");
  }

  fd = open("systest-counter", O_RDONLY);
  if(fd < 0)
    fail("counter final");
  char v;
  read(fd, &v, 1);
  close(fd);
  if(v != 12)
    fail("mutual exclusion result");

  // Simple IPC payload check.
  if(pipe(p) < 0)
    fail("pipe2");
  int pid = fork();
  if(pid == 0){
    close(p[1]);
    char msg[8];
    int n = read(p[0], msg, sizeof(msg));
    if(n != 5 || memcmp(msg, "hello", 5) != 0)
      fail("ipc data");
    exit(0);
  }
  close(p[0]);
  write(p[1], "hello", 5);
  close(p[1]);
  int st;
  wait(&st);
  if(st != 0)
    fail("ipc child");

  printf("systest: sync/ipc OK (counter=%d)\n", v);
}

static void
test_files(void)
{
  struct stat st;

  unlink("systest-dir");
  if(mkdir("systest-dir") < 0)
    fail("mkdir");
  if(chdir("systest-dir") < 0)
    fail("chdir");

  int fd = open("meta", O_CREATE | O_RDWR | O_TRUNC);
  if(fd < 0)
    fail("file create");
  write(fd, "abcdef", 6);
  close(fd);

  if(stat("meta", &st) < 0)
    fail("stat");
  if(st.type != T_FILE || st.size != 6 || st.nlink != 1)
    fail("file metadata");

  if(link("meta", "meta2") < 0)
    fail("link");
  if(stat("meta", &st) < 0 || st.nlink != 2)
    fail("link count");

  if(symlink("meta", "slink") < 0)
    fail("symlink");
  if(lstat("slink", &st) < 0 || st.type != T_SYMLINK)
    fail("symlink metadata");
  if(stat("slink", &st) < 0 || st.type != T_FILE)
    fail("symlink follow");

  if(chdir("..") < 0)
    fail("chdir back");
  unlink("systest-dir/meta2");
  unlink("systest-dir/slink");
  unlink("systest-dir/meta");
  unlink("systest-dir");
  unlink("systest-counter");
  printf("systest: files OK\n");
}

int
main(void)
{
  printf("systest: starting\n");
  test_clock();
  test_process();
  test_sync_ipc();
  test_files();
  printf("systest: PASS\n");
  exit(0);
}
