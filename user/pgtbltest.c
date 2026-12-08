// Page-table metadata tools: PTE inspection, mapping graph, the
// shared usyscall page, Accessed-bit query, and superpage config.
#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/riscv.h"
#include "kernel/memlayout.h"
#include "user/user.h"

static void
fail(char *why)
{
  printf("pgtbltest: %s FAILED\n", why);
  exit(1);
}

static void
print_pte(uint64 va)
{
  uint64 pte = pgpte((void*)va);
  printf("va 0x%lx pte 0x%lx pa 0x%lx perm 0x%lx\n",
         va, pte, PTE2PA(pte), PTE_FLAGS(pte));
}

int
main(void)
{
  printf("pgtbltest: PTE attributes\n");
  for(int i = 0; i < 10; i++)
    print_pte((uint64)i * PGSIZE);
  for(int i = 10; i > 0; i--)
    print_pte(MAXVA - (uint64)i * PGSIZE);

  printf("pgtbltest: mapping graph\n");
  vmprint();
  printf("pgtbltest: vmprint OK\n");

  // The shared read-only page must carry the same pid as getpid.
  for(int i = 0; i < 8; i++){
    int pid = fork();
    if(pid == 0){
      if(ugetpid() != getpid())
        fail("shared pid");
      exit(0);
    }
    if(pid < 0)
      fail("fork");
    int st;
    wait(&st);
    if(st != 0)
      fail("child shared pid");
  }
  printf("pgtbltest: ugetpid OK\n");

  // pgaccess must report and clear PTE_A.
  char *p = sbrk(PGSIZE);
  if(p == SBRK_ERROR)
    fail("sbrk");
  p[0] = 7;
  uint64 bits = 0;
  if(pgaccess(p, 1, &bits) < 0)
    fail("pgaccess");
  if((bits & 1) == 0)
    fail("accessed bit not reported");
  bits = 0;
  if(pgaccess(p, 1, &bits) < 0)
    fail("pgaccess clear");
  if(bits & 1)
    fail("accessed bit not cleared");
  printf("pgtbltest: pgaccess OK\n");

  printf("pgtbltest: superconf old=%d\n", superconf(0));
  printf("pgtbltest: PASS\n");
  exit(0);
}
