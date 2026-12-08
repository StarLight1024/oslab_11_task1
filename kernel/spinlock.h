// Mutual exclusion lock.
struct spinlock {
  uint locked;       // Is the lock held?

  // For debugging:
  char *name;        // Name of lock.
  struct cpu *cpu;   // The cpu holding the lock.
};

// Reader-writer spinlock with writer preference.  Readers increment
// `readers`; a writer owns `writer` and waits for readers to drain.
// `waiting_writers` blocks new readers once a writer is queued, so a
// stream of readers cannot starve writers.
struct rwspinlock {
  uint readers;
  uint writer;
  uint waiting_writers;
};

