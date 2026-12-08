#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "spinlock.h"
#include "proc.h"
#include "defs.h"

struct cpu cpus[NCPU];

struct proc proc[NPROC];

// Global MLFQ ready queues, shared by all CPUs.  A process is in
// exactly one queue while it is RUNNABLE; a RUNNING process is not
// in a queue.  All queue operations take runq.lock before p->lock.
struct runq runq;

struct proc *initproc;

int nextpid = 1;
struct spinlock pid_lock;

extern void forkret(void);
static void freeproc(struct proc *p);

extern char trampoline[]; // trampoline.S

// Helps ensure that wakeups of wait()ing parents are not lost.
// Must be acquired before any p->lock.
struct spinlock wait_lock;

static void sched_start(struct proc *p);
static void rq_push_locked(struct proc *p);
static int rq_remove_locked(struct proc *p);
static struct proc *rq_pop_locked(void);
static int rq_best_level(void);

// Allocate a page for each process's kernel stack.
void
proc_mapstacks(pagetable_t kpgtbl)
{
  struct proc *p;

  for(p = proc; p < &proc[NPROC]; p++){
    char *pa = kalloc();
    if(pa == 0)
      panic("kalloc");
    uint64 va = KSTACK((int)(p - proc));
    kvmmap(kpgtbl, va, (uint64)pa, PGSIZE, PTE_R | PTE_W);
  }
}

// Initialize the process table and scheduler queues.
void
procinit(void)
{
  struct proc *p;

  initlock(&pid_lock, "nextpid");
  initlock(&wait_lock, "wait_lock");
  initlock(&runq.lock, "runq");
  memset(runq.len, 0, sizeof(runq.len));

  for(p = proc; p < &proc[NPROC]; p++){
    initlock(&p->lock, "proc");
    p->state = UNUSED;
    p->kstack = KSTACK((int)(p - proc));
  }
}

int
cpuid(void)
{
  return r_tp();
}

struct cpu*
mycpu(void)
{
  int id = cpuid();
  return &cpus[id];
}

struct proc*
myproc(void)
{
  push_off();
  struct cpu *c = mycpu();
  struct proc *p = c->proc;
  pop_off();
  return p;
}

int
allocpid(void)
{
  int pid;

  acquire(&pid_lock);
  pid = nextpid;
  nextpid = nextpid + 1;
  release(&pid_lock);
  return pid;
}

// Look in the process table for an UNUSED proc.  Initialize it and
// return with p->lock held, or return 0.
static struct proc*
allocproc(void)
{
  struct proc *p;

  for(p = proc; p < &proc[NPROC]; p++){
    acquire(&p->lock);
    if(p->state == UNUSED)
      goto found;
    release(&p->lock);
  }
  return 0;

found:
  p->pid = allocpid();
  p->state = USED;

  // Scheduling and management defaults.
  p->level = 0;
  p->ticks_left = QUANTUM(0);
  p->runtime_ticks = 0;
  p->parent = 0;
  p->chan = 0;
  p->killed = 0;
  p->xstate = 0;
  p->name[0] = 0;
  p->trace_mask = 0;
  p->sandbox_mask = 0;
  p->sandbox_path[0] = 0;
  p->alarm_interval = 0;
  p->alarm_handler = 0;
  p->alarm_ticks = 0;
  p->alarm_active = 0;
  p->alarm_tf = 0;
  p->usyscall = 0;

  // Allocate the trapframe page.
  if((p->trapframe = (struct trapframe *)kalloc()) == 0){
    freeproc(p);
    release(&p->lock);
    return 0;
  }

  // Saved trapframe used by sigreturn while an alarm handler runs.
  if((p->alarm_tf = (struct trapframe *)kalloc()) == 0){
    freeproc(p);
    release(&p->lock);
    return 0;
  }

  // Read-only page shared with user space (ugetpid).
  if((p->usyscall = (struct usyscall *)kalloc()) == 0){
    freeproc(p);
    release(&p->lock);
    return 0;
  }
  p->usyscall->pid = p->pid;

  if((p->pagetable = proc_pagetable(p)) == 0){
    freeproc(p);
    release(&p->lock);
    return 0;
  }

  memset(&p->context, 0, sizeof(p->context));
  p->context.ra = (uint64)forkret;
  p->context.sp = p->kstack + PGSIZE;

  return p;
}

// Free a process structure and the data hanging from it.
// p->lock must be held.
static void
freeproc(struct proc *p)
{
  if(p->trapframe)
    kfree((void*)p->trapframe);
  p->trapframe = 0;
  if(p->alarm_tf)
    kfree((void*)p->alarm_tf);
  p->alarm_tf = 0;
  if(p->usyscall)
    kfree((void*)p->usyscall);
  p->usyscall = 0;
  if(p->pagetable)
    proc_freepagetable(p->pagetable, p->sz);
  p->pagetable = 0;
  p->sz = 0;
  p->pid = 0;
  p->parent = 0;
  p->name[0] = 0;
  p->chan = 0;
  p->killed = 0;
  p->xstate = 0;
  p->level = 0;
  p->ticks_left = 0;
  p->runtime_ticks = 0;
  p->trace_mask = 0;
  p->sandbox_mask = 0;
  p->sandbox_path[0] = 0;
  p->alarm_interval = 0;
  p->alarm_handler = 0;
  p->alarm_ticks = 0;
  p->alarm_active = 0;
  p->state = UNUSED;
}

// Create a user page table with trampoline, trapframe, and the
// shared read-only usyscall page.
pagetable_t
proc_pagetable(struct proc *p)
{
  pagetable_t pagetable;

  pagetable = uvmcreate();
  if(pagetable == 0)
    return 0;

  if(mappages(pagetable, TRAMPOLINE, PGSIZE,
              (uint64)trampoline, PTE_R | PTE_X) < 0){
    uvmfree(pagetable, 0);
    return 0;
  }

  // Map the shared page read-only for user space.
  if(mappages(pagetable, USYSCALL, PGSIZE,
              (uint64)p->usyscall, PTE_R | PTE_U) < 0){
    uvmunmap(pagetable, TRAMPOLINE, 1, 0);
    uvmfree(pagetable, 0);
    return 0;
  }

  if(mappages(pagetable, TRAPFRAME, PGSIZE,
              (uint64)(p->trapframe), PTE_R | PTE_W) < 0){
    uvmunmap(pagetable, USYSCALL, 1, 0);
    uvmunmap(pagetable, TRAMPOLINE, 1, 0);
    uvmfree(pagetable, 0);
    return 0;
  }

  return pagetable;
}

void
proc_freepagetable(pagetable_t pagetable, uint64 sz)
{
  uvmunmap(pagetable, TRAMPOLINE, 1, 0);
  uvmunmap(pagetable, TRAPFRAME, 1, 0);
  uvmunmap(pagetable, USYSCALL, 1, 0);
  uvmfree(pagetable, sz);
}

// Set up the first user process and put it on the MLFQ.
void
userinit(void)
{
  struct proc *p;

  p = allocproc();
  initproc = p;
  p->cwd = namei("/");

  release(&p->lock);
  sched_start(p);
}

int
growproc(int n)
{
  uint64 sz;
  struct proc *p = myproc();

  sz = p->sz;
  if(n > 0){
    if((sz = uvmalloc(p->pagetable, sz, sz + n, PTE_W)) == 0)
      return -1;
  } else if(n < 0){
    sz = uvmdealloc(p->pagetable, sz, sz + n);
  }
  p->sz = sz;
  return 0;
}

int
kfork(void)
{
  int i, pid;
  struct proc *np;
  struct proc *p = myproc();

  if((np = allocproc()) == 0)
    return -1;

  if(uvmcopy(p->pagetable, np->pagetable, p->sz) < 0){
    freeproc(np);
    release(&np->lock);
    return -1;
  }
  np->sz = p->sz;

  *(np->trapframe) = *(p->trapframe);
  np->trapframe->a0 = 0;

  // Management policy is inherited, so a child cannot escape a
  // trace or sandbox by forking.
  np->trace_mask = p->trace_mask;
  np->sandbox_mask = p->sandbox_mask;
  safestrcpy(np->sandbox_path, p->sandbox_path, MAXPATH);

  // Alarm state is per-process and does not carry across fork.
  np->alarm_interval = 0;
  np->alarm_handler = 0;
  np->alarm_ticks = 0;
  np->alarm_active = 0;

  for(i = 0; i < NOFILE; i++)
    if(p->ofile[i])
      np->ofile[i] = filedup(p->ofile[i]);
  np->cwd = idup(p->cwd);

  safestrcpy(np->name, p->name, sizeof(p->name));
  pid = np->pid;
  release(&np->lock);

  acquire(&wait_lock);
  np->parent = p;
  release(&wait_lock);

  sched_start(np);
  return pid;
}

// Pass p's abandoned children to init.
// Caller must hold wait_lock.
void
reparent(struct proc *p)
{
  struct proc *pp;

  for(pp = proc; pp < &proc[NPROC]; pp++){
    if(pp->parent == p){
      pp->parent = initproc;
      wakeup(initproc);
    }
  }
}

void
kexit(int status)
{
  struct proc *p = myproc();

  if(p == initproc)
    panic("init exiting");

  for(int fd = 0; fd < NOFILE; fd++){
    if(p->ofile[fd]){
      struct file *f = p->ofile[fd];
      fileclose(f);
      p->ofile[fd] = 0;
    }
  }

  begin_op();
  iput(p->cwd);
  end_op();
  p->cwd = 0;

  acquire(&wait_lock);
  reparent(p);
  wakeup(p->parent);

  acquire(&p->lock);
  p->xstate = status;
  p->state = ZOMBIE;
  release(&wait_lock);

  sched();
  panic("zombie exit");
}

int
kwait(uint64 addr)
{
  struct proc *pp;
  int havekids, pid;
  struct proc *p = myproc();

  acquire(&wait_lock);

  for(;;){
    havekids = 0;
    for(pp = proc; pp < &proc[NPROC]; pp++){
      if(pp->parent == p){
        acquire(&pp->lock);
        havekids = 1;
        if(pp->state == ZOMBIE){
          pid = pp->pid;
          if(addr != 0 && copyout(p->pagetable, addr, (char*)&pp->xstate,
                                  sizeof(pp->xstate)) < 0){
            release(&pp->lock);
            release(&wait_lock);
            return -1;
          }
          freeproc(pp);
          release(&pp->lock);
          release(&wait_lock);
          return pid;
        }
        release(&pp->lock);
      }
    }

    if(!havekids || killed(p)){
      release(&wait_lock);
      return -1;
    }
    sleep(p, &wait_lock);
  }
}

// ---- MLFQ scheduler -------------------------------------------------

// Append p to the tail of its level's queue.
// Caller holds runq.lock and p->lock.
static void
rq_push_locked(struct proc *p)
{
  int l = p->level;

  if(l < 0 || l >= NLEVEL)
    panic("rq_push: level");
  if(runq.len[l] >= NPROC)
    panic("rq_push: full");
  runq.q[l][runq.len[l]++] = p;
}

// Remove and return the head of the highest non-empty queue.
// Caller holds runq.lock.
static struct proc *
rq_pop_locked(void)
{
  for(int l = 0; l < NLEVEL; l++){
    if(runq.len[l] == 0)
      continue;
    struct proc *p = runq.q[l][0];
    for(int i = 1; i < runq.len[l]; i++)
      runq.q[l][i-1] = runq.q[l][i];
    runq.len[l]--;
    return p;
  }
  return 0;
}

// Remove p from whichever queue is in.  Caller holds runq.lock and
// p->lock.  Returns 1 if found.
static int
rq_remove_locked(struct proc *p)
{
  for(int l = 0; l < NLEVEL; l++){
    for(int i = 0; i < runq.len[l]; i++){
      if(runq.q[l][i] != p)
        continue;
      for(int j = i; j + 1 < runq.len[l]; j++)
        runq.q[l][j] = runq.q[l][j+1];
      runq.len[l]--;
      return 1;
    }
  }
  return 0;
}

static int
rq_best_level(void)
{
  int best = -1;

  acquire(&runq.lock);
  for(int l = 0; l < NLEVEL; l++){
    if(runq.len[l] > 0){
      best = l;
      break;
    }
  }
  release(&runq.lock);
  return best;
}

// First scheduling of a new process: highest level, full quantum.
// Caller must not hold p->lock or runq.lock.
static void
sched_start(struct proc *p)
{
  acquire(&runq.lock);
  acquire(&p->lock);
  p->level = 0;
  p->ticks_left = QUANTUM(0);
  p->state = RUNNABLE;
  rq_push_locked(p);
  release(&p->lock);
  release(&runq.lock);
}

// Periodic anti-starvation boost.  Called once per BOOST_INTERVAL
// ticks from the CPU 0 timer interrupt.
void
sched_boost(void)
{
  struct proc *p;

  for(p = proc; p < &proc[NPROC]; p++){
    acquire(&runq.lock);
    acquire(&p->lock);
    if(p->state != UNUSED){
      p->level = 0;
      p->ticks_left = QUANTUM(0);
      if(p->state == RUNNABLE && rq_remove_locked(p))
        rq_push_locked(p);
      // RUNNING processes are picked up at their next tick;
      // SLEEPING processes are queued at level 0 by wakeup().
    }
    release(&p->lock);
    release(&runq.lock);
  }
}

// Called from the timer interrupt for the running process.
void
sched_tick(void)
{
  struct proc *p = myproc();
  int need_resched = 0;

  if(p == 0)
    return;

  acquire(&p->lock);
  if(p->ticks_left > 0)
    p->ticks_left--;
  p->runtime_ticks++;
  if(p->ticks_left == 0){
    if(p->level < NLEVEL-1)
      p->level++;
    p->ticks_left = QUANTUM(p->level);
    need_resched = 1;
  }
  int level = p->level;
  release(&p->lock);

  if(!need_resched){
    int best = rq_best_level();
    if(best >= 0 && best < level)
      need_resched = 1;
  }
  if(need_resched)
    yield();
}

// Per-CPU scheduler.  Each CPU independently picks the highest
// priority runnable process from the global MLFQ, so the single
// queue is shared safely by all cores.
void
scheduler(void)
{
  struct proc *p;
  struct cpu *c = mycpu();

  c->proc = 0;
  for(;;){
    intr_on();
    intr_off();

    acquire(&runq.lock);
    p = rq_pop_locked();
    release(&runq.lock);
    if(p == 0){
      asm volatile("wfi");
      continue;
    }

    acquire(&p->lock);
    if(p->state != RUNNABLE)
      panic("scheduler: not runnable");
    p->state = RUNNING;
    c->proc = p;
    swtch(&c->context, &p->context);
    c->proc = 0;

    // Decide before dropping p->lock: after kexit(), the parent
    // may free p as soon as we release the lock.
    int requeue = (p->state == RUNNABLE);
    release(&p->lock);

    if(requeue){
      acquire(&runq.lock);
      acquire(&p->lock);
      rq_push_locked(p);
      release(&p->lock);
      release(&runq.lock);
    }
  }
}

void
sched(void)
{
  int intena;
  struct proc *p = myproc();

  if(!holding(&p->lock))
    panic("sched p->lock");
  if(mycpu()->noff != 1)
    panic("sched locks");
  if(p->state == RUNNING)
    panic("sched RUNNING");
  if(intr_get())
    panic("sched interruptible");

  intena = mycpu()->intena;
  swtch(&p->context, &mycpu()->context);
  mycpu()->intena = intena;
}

void
yield(void)
{
  struct proc *p = myproc();

  acquire(&p->lock);
  p->state = RUNNABLE;
  sched();
  release(&p->lock);
}

void
forkret(void)
{
  extern char userret[];
  static int first = 1;
  struct proc *p = myproc();

  release(&p->lock);

  if(first){
    fsinit(ROOTDEV);
    first = 0;
    __sync_synchronize();
    p->trapframe->a0 = kexec("/init", (char *[]){ "/init", 0 });
    if(p->trapframe->a0 == -1)
      panic("exec");
  }

  prepare_return();
  uint64 satp = MAKE_SATP(p->pagetable);
  uint64 trampoline_userret = TRAMPOLINE + (userret - trampoline);
  ((void (*)(uint64))trampoline_userret)(satp);
}

void
sleep(void *chan, struct spinlock *lk)
{
  struct proc *p = myproc();

  acquire(&p->lock);
  release(lk);

  p->chan = chan;
  p->state = SLEEPING;

  sched();

  p->chan = 0;
  release(&p->lock);
  acquire(lk);
}

// Wake all processes sleeping on chan.  Caller holds the condition
// lock.  Lock order: runq.lock then p->lock.
void
wakeup(void *chan)
{
  struct proc *p;
  struct proc *me = myproc();

  acquire(&runq.lock);
  for(p = proc; p < &proc[NPROC]; p++){
    if(p == me)
      continue;
    acquire(&p->lock);
    if(p->state == SLEEPING && p->chan == chan){
      p->state = RUNNABLE;
      p->ticks_left = QUANTUM(p->level);
      rq_push_locked(p);
    }
    release(&p->lock);
  }
  release(&runq.lock);
}

int
kkill(int pid)
{
  struct proc *p;

  acquire(&runq.lock);
  for(p = proc; p < &proc[NPROC]; p++){
    acquire(&p->lock);
    if(p->pid == pid){
      p->killed = 1;
      if(p->state == SLEEPING){
        p->state = RUNNABLE;
        p->ticks_left = QUANTUM(p->level);
        rq_push_locked(p);
      }
      release(&p->lock);
      release(&runq.lock);
      return 0;
    }
    release(&p->lock);
  }
  release(&runq.lock);
  return -1;
}

void
setkilled(struct proc *p)
{
  acquire(&p->lock);
  p->killed = 1;
  release(&p->lock);
}

int
killed(struct proc *p)
{
  int k;

  acquire(&p->lock);
  k = p->killed;
  release(&p->lock);
  return k;
}

int
either_copyout(int user_dst, uint64 dst, void *src, uint64 len)
{
  struct proc *p = myproc();
  if(user_dst)
    return copyout(p->pagetable, dst, src, len);
  memmove((char*)dst, src, len);
  return 0;
}

int
either_copyin(void *dst, int user_src, uint64 src, uint64 len)
{
  struct proc *p = myproc();
  if(user_src)
    return copyin(p->pagetable, dst, src, len);
  memmove(dst, (char*)src, len);
  return 0;
}

// Count live process slots.  Used by sysinfo and the scheduler
// management tools.
uint
nproc(void)
{
  uint n = 0;

  for(struct proc *p = proc; p < &proc[NPROC]; p++){
    acquire(&p->lock);
    if(p->state != UNUSED)
      n++;
    release(&p->lock);
  }
  return n;
}

void
procdump(void)
{
  static char *states[] = {
  [UNUSED]    "unused",
  [USED]      "used",
  [SLEEPING]  "sleep ",
  [RUNNABLE]  "runble",
  [RUNNING]   "run   ",
  [ZOMBIE]    "zombie"
  };
  struct proc *p;
  char *state;

  printf("\npid state level left ticks name\n");
  for(p = proc; p < &proc[NPROC]; p++){
    int pid, level, left, runtime;
    char name[16];

    acquire(&p->lock);
    if(p->state == UNUSED){
      release(&p->lock);
      continue;
    }
    if(p->state >= 0 && p->state < NELEM(states) && states[p->state])
      state = states[p->state];
    else
      state = "???";
    pid = p->pid;
    level = p->level;
    left = p->ticks_left;
    runtime = p->runtime_ticks;
    safestrcpy(name, p->name, sizeof(name));
    release(&p->lock);

    // Print only after dropping p->lock: printf takes its own locks.
    printf("%d %s level=%d left=%d ticks=%d %s\n",
           pid, state, level, left, runtime, name);
  }
}
