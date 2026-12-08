// Physical memory allocator.
//
// Each CPU owns a free list and a lock.  Allocation first tries the
// local list; if it is empty, the allocator steals the whole free
// list of another CPU (lab 7).  Splitting the global free-list lock
// removes the main allocator bottleneck on multiprocessors.
//
// Every physical page also has a reference count.  COW forks map one
// physical page into several address spaces, so kfree() returns a page
// to the free list only after its last reference is gone (lab 6).

#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "riscv.h"
#include "defs.h"

void freerange(void *pa_start, void *pa_end);

extern char end[]; // first address after kernel, defined by kernel.ld.

struct run {
  struct run *next;
};

struct kmem {
  struct spinlock lock;
  struct run *freelist;
  uint64 nfree;       // pages on this list
  uint64 steals;      // pages obtained by stealing (diagnostics)
};

struct kmem kmem[NCPU];

// One reference count per physical page.  ref_lock protects the
// array; the free-list locks protect list membership.
#define NPAGES ((PHYSTOP - KERNBASE) / PGSIZE)
static uint16 refcnt[NPAGES];
static struct spinlock ref_lock;

static int
paidx(uint64 pa)
{
  return (pa - KERNBASE) / PGSIZE;
}

void
kinit(void)
{
  for(int i = 0; i < NCPU; i++){
    initlock(&kmem[i].lock, "kmem");
    kmem[i].freelist = 0;
    kmem[i].nfree = 0;
    kmem[i].steals = 0;
  }
  initlock(&ref_lock, "kref");
  freerange(end, (void*)PHYSTOP);
}

void
freerange(void *pa_start, void *pa_end)
{
  char *p;

  p = (char*)PGROUNDUP((uint64)pa_start);
  for(; p + PGSIZE <= (char*)pa_end; p += PGSIZE){
    // Pages start with one reference; kfree drops it to zero and
    // places the page on a free list.
    refcnt[paidx((uint64)p)] = 1;
    kfree(p);
  }
}

// Add one reference to a page that is already mapped.
void
kaddref(uint64 pa)
{
  if(pa % PGSIZE || pa < KERNBASE || pa >= PHYSTOP)
    panic("kaddref");

  acquire(&ref_lock);
  if(refcnt[paidx(pa)] == 0)
    panic("kaddref: freed page");
  refcnt[paidx(pa)]++;
  release(&ref_lock);
}

// Number of mappings of a page.  Panics on a freed page so that a
// bad COW reference count is caught immediately.
int
krefget(uint64 pa)
{
  int n;

  if(pa % PGSIZE || pa < KERNBASE || pa >= PHYSTOP)
    panic("krefget");

  acquire(&ref_lock);
  if(refcnt[paidx(pa)] == 0)
    panic("krefget: freed page");
  n = refcnt[paidx(pa)];
  release(&ref_lock);
  return n;
}

// Free a page.  The last reference fills it with junk and returns
// it to the current CPU's free list.
void
kfree(void *pa)
{
  struct run *r;
  int last;

  if(((uint64)pa % PGSIZE) != 0 || (char*)pa < end || (uint64)pa >= PHYSTOP)
    panic("kfree");

  acquire(&ref_lock);
  if(refcnt[paidx((uint64)pa)] == 0)
    panic("kfree: page not referenced");
  last = (--refcnt[paidx((uint64)pa)] == 0);
  release(&ref_lock);

  if(!last)
    return;

  // Fill with junk to catch dangling references.
  memset(pa, 1, PGSIZE);

  r = (struct run*)pa;

  push_off();
  int id = cpuid();
  acquire(&kmem[id].lock);
  r->next = kmem[id].freelist;
  kmem[id].freelist = r;
  kmem[id].nfree++;
  release(&kmem[id].lock);
  pop_off();
}

// Allocate one page.  Try the local free list, then steal another
// CPU's list.  Local first preserves locality; stealing keeps all
// CPUs making progress when the local list runs dry.
void *
kalloc(void)
{
  struct run *r = 0;

  push_off();
  int id = cpuid();

  acquire(&kmem[id].lock);
  r = kmem[id].freelist;
  if(r){
    kmem[id].freelist = r->next;
    kmem[id].nfree--;
  }
  release(&kmem[id].lock);

  if(r == 0){
    for(int i = 1; i < NCPU; i++){
      int j = (id + i) % NCPU;
      struct run *steal = 0;
      uint64 count = 0;

      acquire(&kmem[j].lock);
      if(kmem[j].freelist){
        steal = kmem[j].freelist;
        count = kmem[j].nfree;
        kmem[j].freelist = 0;
        kmem[j].nfree = 0;
      }
      release(&kmem[j].lock);

      if(steal){
        acquire(&kmem[id].lock);
        kmem[id].freelist = steal;
        kmem[id].nfree += count;
        kmem[id].steals += count;
        r = kmem[id].freelist;
        kmem[id].freelist = r->next;
        kmem[id].nfree--;
        release(&kmem[id].lock);
        break;
      }
    }
  }

  pop_off();

  if(r){
    acquire(&ref_lock);
    refcnt[paidx((uint64)r)] = 1;
    release(&ref_lock);
    memset((char*)r, 5, PGSIZE); // fill with junk
  }
  return (void*)r;
}

uint
kfreepages_on(int cpu)
{
  uint n;

  if(cpu < 0 || cpu >= NCPU)
    return 0;
  acquire(&kmem[cpu].lock);
  n = kmem[cpu].nfree;
  release(&kmem[cpu].lock);
  return n;
}

uint
kfreepages(void)
{
  uint n = 0;

  for(int i = 0; i < NCPU; i++)
    n += kfreepages_on(i);
  return n;
}

uint64
kfreemem(void)
{
  return (uint64)kfreepages() * PGSIZE;
}

