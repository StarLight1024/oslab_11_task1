// Mutual exclusion spin locks.

#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "riscv.h"
#include "proc.h"
#include "defs.h"

void
initlock(struct spinlock *lk, char *name)
{
  lk->name = name;
  lk->locked = 0;
  lk->cpu = 0;
}

// Acquire the lock.
// Loops (spins) until the lock is acquired.
void
acquire(struct spinlock *lk)
{
  push_off(); // disable interrupts to avoid deadlock.
  if(holding(lk))
    panic("acquire");

  // On RISC-V, sync_lock_test_and_set turns into an atomic swap:
  //   a5 = 1
  //   s1 = &lk->locked
  //   amoswap.w.aq a5, a5, (s1)
  while(__sync_lock_test_and_set(&lk->locked, 1) != 0)
    ;

  // Tell the C compiler and the processor to not move loads or stores
  // past this point, to ensure that the critical section's memory
  // references happen strictly after the lock is acquired.
  // On RISC-V, this emits a fence instruction.
  __sync_synchronize();

  // Record info about lock acquisition for holding() and debugging.
  lk->cpu = mycpu();
}

// Release the lock.
void
release(struct spinlock *lk)
{
  if(!holding(lk))
    panic("release");

  lk->cpu = 0;

  // Tell the C compiler and the CPU to not move loads or stores
  // past this point, to ensure that all the stores in the critical
  // section are visible to other CPUs before the lock is released,
  // and that loads in the critical section occur strictly before
  // the lock is released.
  // On RISC-V, this emits a fence instruction.
  __sync_synchronize();

  // Release the lock, equivalent to lk->locked = 0.
  // This code doesn't use a C assignment, since the C standard
  // implies that an assignment might be implemented with
  // multiple store instructions.
  // On RISC-V, sync_lock_release turns into an atomic swap:
  //   s1 = &lk->locked
  //   amoswap.w zero, zero, (s1)
  __sync_lock_release(&lk->locked);

  pop_off();
}

// ---- Reader-writer spinlock -------------------------------------
//
// The atomic operations provide the mutual exclusion; push_off() is
// still required around a hold, because an interrupt handler on the
// same CPU could otherwise spin forever on the same lock.

static void
read_acquire_inner(struct rwspinlock *rwlk)
{
  for(;;){
    // Writer preference: do not enter while a writer waits or holds.
    while(__atomic_load_n(&rwlk->writer, __ATOMIC_SEQ_CST) != 0 ||
          __atomic_load_n(&rwlk->waiting_writers, __ATOMIC_SEQ_CST) != 0)
      ;
    __atomic_fetch_add(&rwlk->readers, 1, __ATOMIC_SEQ_CST);
    if(__atomic_load_n(&rwlk->writer, __ATOMIC_SEQ_CST) == 0 &&
       __atomic_load_n(&rwlk->waiting_writers, __ATOMIC_SEQ_CST) == 0)
      return;
    __atomic_fetch_sub(&rwlk->readers, 1, __ATOMIC_SEQ_CST);
  }
}

static void
read_release_inner(struct rwspinlock *rwlk)
{
  uint old = __atomic_fetch_sub(&rwlk->readers, 1, __ATOMIC_SEQ_CST);
  if(old == 0)
    panic("read_release");
}

static void
write_acquire_inner(struct rwspinlock *rwlk)
{
  __atomic_fetch_add(&rwlk->waiting_writers, 1, __ATOMIC_SEQ_CST);

  for(;;){
    uint expected = 0;
    if(__atomic_compare_exchange_n(&rwlk->writer, &expected, 1,
                                   0, __ATOMIC_SEQ_CST,
                                   __ATOMIC_SEQ_CST))
      break;
  }

  while(__atomic_load_n(&rwlk->readers, __ATOMIC_SEQ_CST) != 0)
    ;
}

static void
write_release_inner(struct rwspinlock *rwlk)
{
  if(__atomic_load_n(&rwlk->writer, __ATOMIC_SEQ_CST) == 0)
    panic("write_release");
  uint old = __atomic_fetch_sub(&rwlk->waiting_writers, 1,
                                __ATOMIC_SEQ_CST);
  if(old == 0)
    panic("write_release count");
  __atomic_store_n(&rwlk->writer, 0, __ATOMIC_SEQ_CST);
}

void
initrwlock(struct rwspinlock *rwlk)
{
  __atomic_store_n(&rwlk->readers, 0, __ATOMIC_SEQ_CST);
  __atomic_store_n(&rwlk->writer, 0, __ATOMIC_SEQ_CST);
  __atomic_store_n(&rwlk->waiting_writers, 0, __ATOMIC_SEQ_CST);
}

void
read_acquire(struct rwspinlock *rwlk)
{
  push_off();
  read_acquire_inner(rwlk);
}

void
read_release(struct rwspinlock *rwlk)
{
  read_release_inner(rwlk);
  pop_off();
}

void
write_acquire(struct rwspinlock *rwlk)
{
  push_off();
  write_acquire_inner(rwlk);
}

void
write_release(struct rwspinlock *rwlk)
{
  write_release_inner(rwlk);
  pop_off();
}

// Check whether this cpu is holding the lock.
// Interrupts must be off.
int
holding(struct spinlock *lk)
{
  int r;
  r = (lk->locked && lk->cpu == mycpu());
  return r;
}

// push_off/pop_off are like intr_off()/intr_on() except that they are matched:
// it takes two pop_off()s to undo two push_off()s.  Also, if interrupts
// are initially off, then push_off, pop_off leaves them off.

void
push_off(void)
{
  int old = intr_get();

  // disable interrupts to prevent an involuntary context
  // switch while using mycpu().
  intr_off();

  if(mycpu()->noff == 0)
    mycpu()->intena = old;
  mycpu()->noff += 1;
}

void
pop_off(void)
{
  struct cpu *c = mycpu();
  if(intr_get())
    panic("pop_off - interruptible");
  if(c->noff < 1)
    panic("pop_off");
  c->noff -= 1;
  if(c->noff == 0 && c->intena)
    intr_on();
}
