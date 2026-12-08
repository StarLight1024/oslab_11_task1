#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "proc.h"
#include "vm.h"
#include "sysinfo.h"

// Set by kernel/vm.c; 1 means the kernel direct map uses 2 MiB
// megapages (configurable at build time).
extern int superpage_mode;

uint64
sys_exit(void)
{
  int n;
  argint(0, &n);
  kexit(n);
  return 0;  // not reached
}

uint64
sys_getpid(void)
{
  return myproc()->pid;
}

uint64
sys_fork(void)
{
  return kfork();
}

uint64
sys_wait(void)
{
  uint64 p;
  argaddr(0, &p);
  return kwait(p);
}

uint64
sys_sbrk(void)
{
  uint64 addr;
  int t;
  int n;

  argint(0, &n);
  argint(1, &t);
  addr = myproc()->sz;

  if(t == SBRK_EAGER || n < 0) {
    if(growproc(n) < 0)
      return -1;
  } else {
    // Lazily allocate memory: increase the size only.  vmfault()
    // supplies a zero page on first touch.
    if(addr + n < addr)
      return -1;
    myproc()->sz += n;
  }
  return addr;
}

uint64
sys_pause(void)
{
  int n;
  uint ticks0, now;

  argint(0, &n);
  if(n < 0)
    n = 0;

  // ticks_wait_lock is the sleep condition lock; tickslock is only
  // held while reading the counter.
  acquire(&ticks_wait_lock);
  read_acquire(&tickslock);
  ticks0 = ticks;
  read_release(&tickslock);

  for(;;){
    read_acquire(&tickslock);
    now = ticks;
    read_release(&tickslock);

    if(now - ticks0 >= n)
      break;
    if(killed(myproc())){
      release(&ticks_wait_lock);
      return -1;
    }
    sleep(&ticks, &ticks_wait_lock);
  }
  release(&ticks_wait_lock);
  return 0;
}

uint64
sys_kill(void)
{
  int pid;
  argint(0, &pid);
  return kkill(pid);
}

uint64
sys_uptime(void)
{
  uint xticks;

  read_acquire(&tickslock);
  xticks = ticks;
  read_release(&tickslock);
  return xticks;
}

// ---- System-call management (lab 3, final task 1) ----------------

uint64
sys_trace(void)
{
  int mask;
  argint(0, &mask);
  myproc()->trace_mask = (uint)mask;
  return 0;
}

uint64
sys_sysinfo(void)
{
  uint64 addr;
  struct sysinfo si;

  argaddr(0, &addr);
  si.freemem = kfreemem();
  si.nproc = nproc();
  si.nfree_pages = kfreepages();
  read_acquire(&tickslock);
  si.ticks = ticks;
  read_release(&tickslock);

  if(copyout(myproc()->pagetable, addr, (char*)&si, sizeof(si)) < 0)
    return -1;
  return 0;
}

uint64
sys_interpose(void)
{
  int mask;
  char path[MAXPATH];

  argint(0, &mask);
  if(argstr(1, path, MAXPATH) < 0)
    return -1;

  struct proc *p = myproc();
  p->sandbox_mask = (uint)mask;
  safestrcpy(p->sandbox_path, path, MAXPATH);
  return 0;
}

// ---- Trap tools (lab 5) ------------------------------------------

uint64
sys_sigalarm(void)
{
  int interval;
  uint64 handler;
  struct proc *p = myproc();

  argint(0, &interval);
  argaddr(1, &handler);
  if(interval < 0)
    return -1;

  p->alarm_interval = interval;
  p->alarm_handler = handler;
  p->alarm_ticks = 0;
  // Do not clear alarm_active here: a handler may call sigalarm(0,0)
  // and must still be able to sigreturn() to the interrupted context.
  return 0;
}

uint64
sys_sigreturn(void)
{
  struct proc *p = myproc();

  if(!p->alarm_active || p->alarm_tf == 0)
    return -1;

  // Restore the user context saved when the alarm fired.  The
  // return value in a0 is written by syscall() afterwards.
  memmove(p->trapframe, p->alarm_tf, sizeof(struct trapframe));
  p->alarm_active = 0;
  return p->trapframe->a0;
}

uint64
sys_backtrace(void)
{
  backtrace();
  return 0;
}

uint64
sys_timerinfo(void)
{
  uint64 addr;
  struct timerinfo ti;
  struct proc *p = myproc();

  argaddr(0, &addr);
  read_acquire(&tickslock);
  ti.ticks = ticks;
  read_release(&tickslock);
  ti.uptime_sec = ti.ticks / 10;
  ti.cpu = cpuid();
  ti.pid = p->pid;

  acquire(&p->lock);
  ti.level = p->level;
  ti.ticks_left = p->ticks_left;
  ti.runtime_ticks = p->runtime_ticks;
  release(&p->lock);

  if(copyout(p->pagetable, addr, (char*)&ti, sizeof(ti)) < 0)
    return -1;
  return 0;
}

// ---- Memory-management tools (lab 4, final task 1) ---------------

uint64
sys_pgpte(void)
{
  uint64 va;
  struct proc *p = myproc();

  argaddr(0, &va);
  pte_t *pte = pgpte(p->pagetable, va);
  return pte ? *pte : 0;
}

uint64
sys_vmprint(void)
{
  vmprint(myproc()->pagetable);
  return 0;
}

uint64
sys_pgaccess(void)
{
  uint64 start, buf;
  int npages;
  struct proc *p = myproc();

  argaddr(0, &start);
  argint(1, &npages);
  argaddr(2, &buf);
  return pgaccess(p->pagetable, start, npages, buf);
}

uint64
sys_superconf(void)
{
  int mode;
  int old = superpage_mode;

  argint(0, &mode);
  // 0 queries the boot-time choice.  The direct map cannot be
  // rebuilt safely at run time, so selecting the current mode is
  // accepted and a different mode is rejected.
  if(mode == 0)
    return old;
  if(mode == old)
    return old;
  return -1;
}

// ---- Scheduler and kernel-data queries ---------------------------

uint64
sys_getlevel(void)
{
  struct proc *p = myproc();
  int level;

  acquire(&p->lock);
  level = p->level;
  release(&p->lock);
  return level;
}

uint64
sys_procdump(void)
{
  procdump();
  return 0;
}

uint64
sys_cpuinfo(void)
{
  uint64 addr;
  struct cpuinfo ci;

  argaddr(0, &addr);
  memset(&ci, 0, sizeof(ci));
  ci.ncpu = NCPU;

  for(int i = 0; i < NCPU; i++){
    // A CPU is online once its scheduler saved a return context.
    if(cpus[i].context.ra != 0)
      ci.online++;
    ci.free_pages[i] = kfreepages_on(i);
  }

  if(copyout(myproc()->pagetable, addr, (char*)&ci, sizeof(ci)) < 0)
    return -1;
  return 0;
}
