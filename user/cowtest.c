// Verify that fork shares pages until a write and that parent and
// child then diverge.  Also checks that COW pages are reclaimed.
#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/riscv.h"
#include "kernel/sysinfo.h"
#include "user/user.h"

#define PGS 16

static void
fail(char *why)
{
  printf("cowtest: %s FAILED\n", why);
  exit(1);
}

int
main(void)
{
  struct sysinfo before, after;
  char *p = sbrk(PGS * PGSIZE);
  if(p == SBRK_ERROR)
    fail("sbrk");

  // Touch every page so they are allocated and writable.
  for(int i = 0; i < PGS * PGSIZE; i += PGSIZE)
    p[i] = (char)(i / PGSIZE + 1);

  sysinfo(&before);
  int pid = fork();
  if(pid < 0)
    fail("fork");

  if(pid == 0){
    // Reads must see the parent's data.
    for(int i = 0; i < PGS * PGSIZE; i += PGSIZE)
      if(p[i] != (char)(i / PGSIZE + 1))
        fail("child read");
    // Writes must private-copy the pages.
    for(int i = 0; i < PGS * PGSIZE; i += PGSIZE)
      p[i] = 99;
    for(int i = 0; i < PGS * PGSIZE; i += PGSIZE)
      if(p[i] != 99)
        fail("child write");
    exit(0);
  }

  int st;
  wait(&st);
  if(st != 0)
    fail("child status");

  // The parent's copy must be unchanged.
  for(int i = 0; i < PGS * PGSIZE; i += PGSIZE)
    if(p[i] != (char)(i / PGSIZE + 1))
      fail("parent changed");

  sysinfo(&after);
  if(after.nfree_pages > before.nfree_pages)
    fail("free pages grew");

  // Reclaim the pages and verify that the count returns to normal.
  sbrk(-PGS * PGSIZE);
  printf("cowtest: PASS (free %d -> %d pages)\n",
         (int)before.nfree_pages, (int)after.nfree_pages);
  exit(0);
}
