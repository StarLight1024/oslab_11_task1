// Tests for symbolic links.
#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/fcntl.h"
#include "user/user.h"

static char *chain[11] = {
  "st_c0", "st_c1", "st_c2", "st_c3", "st_c4", "st_c5",
  "st_c6", "st_c7", "st_c8", "st_c9", "st_c10",
};

static char *files[] = {
  "st_a", "st_b", "st_dangle", "st_target", "st_loop1", "st_loop2",
  "st_self", "st_file", "st_empty", "st_u", "st_c0", "st_c1", "st_c2", "st_c3",
  "st_c4", "st_c5", "st_c6", "st_c7", "st_c8", "st_c9", "st_c10",
};

static void
failed(char *what)
{
  printf("symlinktest: %s FAILED\n", what);
  exit(1);
}

static void
write_file(char *path, char *data)
{
  int fd, n;

  fd = open(path, O_CREATE | O_WRONLY | O_TRUNC);
  if(fd < 0)
    failed("open for write");
  n = strlen(data);
  if(write(fd, data, n) != n)
    failed("write");
  close(fd);
}

static void
expect_file(char *path, char *data, char *what)
{
  char buf[64];
  int fd, n, len;

  fd = open(path, O_RDONLY);
  if(fd < 0)
    failed(what);
  len = strlen(data);
  n = read(fd, buf, sizeof(buf));
  close(fd);
  if(n != len || memcmp(buf, data, len) != 0)
    failed(what);
}

static void
expect_open_fails(char *path, char *what)
{
  int fd;

  fd = open(path, O_RDONLY);
  if(fd >= 0){
    close(fd);
    failed(what);
  }
}

static void
cleanup(void)
{
  for(int i = 0; i < sizeof(files)/sizeof(files[0]); i++)
    unlink(files[i]);
}

int
main(void)
{
  int fd, i;

  cleanup();

  // 1. Reading through a link sees the target's data.
  write_file("st_a", "hello");
  if(symlink("st_a", "st_b") < 0)
    failed("create");
  expect_file("st_b", "hello", "read through link");

  // 2. Writing through a link changes the target.
  fd = open("st_b", O_WRONLY | O_TRUNC);
  if(fd < 0)
    failed("open link for write");
  if(write(fd, "world", 5) != 5)
    failed("write through link");
  close(fd);
  expect_file("st_a", "world", "write through link");

  // 3. A dangling link fails, then works once its target exists.
  if(symlink("st_target", "st_dangle") < 0)
    failed("create dangling link");
  expect_open_fails("st_dangle", "dangling link opened");
  write_file("st_target", "found");
  expect_file("st_dangle", "found", "link after target created");

  // 4. A cycle is stopped by the depth limit.
  if(symlink("st_loop2", "st_loop1") < 0 ||
     symlink("st_loop1", "st_loop2") < 0)
    failed("create loop");
  expect_open_fails("st_loop1", "link loop opened");

  // 5. A link to itself is stopped too.
  if(symlink("st_self", "st_self") < 0)
    failed("create self link");
  expect_open_fails("st_self", "self link opened");

  // 6. Ten links are followed; eleven exceed the limit.
  write_file("st_file", "deep");
  for(i = 0; i < 10; i++)
    if(symlink(i == 0 ? "st_file" : chain[i-1], chain[i]) < 0)
      failed("create chain");
  expect_file(chain[9], "deep", "ten links followed");
  if(symlink(chain[9], chain[10]) < 0)
    failed("create eleventh link");
  expect_open_fails(chain[10], "eleven links followed");

  // 7. Unlinking a link removes the link, not its target.
  write_file("st_a", "keep");
  if(symlink("st_a", "st_u") < 0)
    failed("create link to unlink");
  if(unlink("st_u") < 0)
    failed("unlink link");
  expect_open_fails("st_u", "unlinked link still opens");
  expect_file("st_a", "keep", "unlink removed the target");

  // 8. Creating a link over an existing name fails.
  if(symlink("st_a", "st_a") != -1)
    failed("symlink replaced a file");
  if(symlink("st_a", "st_b") != -1)
    failed("symlink replaced a link");

  // 9. An empty target is rejected.
  if(symlink("", "st_empty") != -1)
    failed("empty target accepted");

  cleanup();
  printf("symlinktest: all tests passed\n");
  exit(0);
}
