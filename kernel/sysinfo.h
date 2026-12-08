// Kernel data published to user space by the management tools.
// Keep this header free of kernel-only types so user programs can
// include it directly.

#include "types.h"
#include "param.h"

struct sysinfo {
  uint64 freemem;      // free physical memory, in bytes
  uint64 nproc;        // active process slots
  uint64 nfree_pages;  // free physical pages
  uint64 ticks;        // clock ticks since boot
};

struct timerinfo {
  uint ticks;          // clock ticks since boot
  uint uptime_sec;     // approximate uptime in seconds
  uint cpu;            // CPU that handled this call
  uint pid;            // caller pid
  uint level;          // caller MLFQ level
  uint ticks_left;     // caller's remaining quantum
  uint runtime_ticks;  // caller's total CPU ticks
};

struct cpuinfo {
  uint ncpu;           // configured CPUs
  uint online;         // CPUs that have entered the scheduler
  uint free_pages[NCPU]; // per-CPU free-page counters
};
