#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "spinlock.h"
#include "proc.h"
#include "syscall.h"
#include "defs.h"

// Fetch the uint64 at addr from the current process.
int
fetchaddr(uint64 addr, uint64 *ip)
{
  struct proc *p = myproc();
  if(addr >= p->sz || addr+sizeof(uint64) > p->sz) // both tests needed, in case of overflow
    return -1;
  if(copyin(p->pagetable, (char *)ip, addr, sizeof(*ip)) != 0)
    return -1;
  return 0;
}

// Fetch the nul-terminated string at addr from the current process.
// Returns length of string, not including nul, or -1 for error.
int
fetchstr(uint64 addr, char *buf, int max)
{
  struct proc *p = myproc();
  if(copyinstr(p->pagetable, buf, addr, max) < 0)
    return -1;
  return strlen(buf);
}

static uint64
argraw(int n)
{
  struct proc *p = myproc();
  switch (n) {
  case 0:
    return p->trapframe->a0;
  case 1:
    return p->trapframe->a1;
  case 2:
    return p->trapframe->a2;
  case 3:
    return p->trapframe->a3;
  case 4:
    return p->trapframe->a4;
  case 5:
    return p->trapframe->a5;
  }
  panic("argraw");
  return -1;
}

// Fetch the nth 32-bit system call argument.
void
argint(int n, int *ip)
{
  *ip = argraw(n);
}

// Retrieve an argument as a pointer.
// Doesn't check for legality, since
// copyin/copyout will do that.
void
argaddr(int n, uint64 *ip)
{
  *ip = argraw(n);
}

// Fetch the nth word-sized system call argument as a null-terminated string.
// Copies into buf, at most max.
// Returns string length if OK (including nul), -1 if error.
int
argstr(int n, char *buf, int max)
{
  uint64 addr;
  argaddr(n, &addr);
  return fetchstr(addr, buf, max);
}

// Prototypes for the functions that handle system calls.
extern uint64 sys_fork(void);
extern uint64 sys_exit(void);
extern uint64 sys_wait(void);
extern uint64 sys_pipe(void);
extern uint64 sys_read(void);
extern uint64 sys_kill(void);
extern uint64 sys_exec(void);
extern uint64 sys_fstat(void);
extern uint64 sys_chdir(void);
extern uint64 sys_dup(void);
extern uint64 sys_getpid(void);
extern uint64 sys_sbrk(void);
extern uint64 sys_pause(void);
extern uint64 sys_uptime(void);
extern uint64 sys_open(void);
extern uint64 sys_write(void);
extern uint64 sys_mknod(void);
extern uint64 sys_unlink(void);
extern uint64 sys_link(void);
extern uint64 sys_mkdir(void);
extern uint64 sys_close(void);
extern uint64 sys_symlink(void);
extern uint64 sys_trace(void);
extern uint64 sys_sysinfo(void);
extern uint64 sys_interpose(void);
extern uint64 sys_sigalarm(void);
extern uint64 sys_sigreturn(void);
extern uint64 sys_pgpte(void);
extern uint64 sys_vmprint(void);
extern uint64 sys_pgaccess(void);
extern uint64 sys_superconf(void);
extern uint64 sys_backtrace(void);
extern uint64 sys_timerinfo(void);
extern uint64 sys_getlevel(void);
extern uint64 sys_procdump(void);
extern uint64 sys_cpuinfo(void);
extern uint64 sys_lstat(void);

// An array mapping syscall numbers from syscall.h
// to the function that handles the system call.
static uint64 (*syscalls[])(void) = {
[SYS_fork]    sys_fork,
[SYS_exit]    sys_exit,
[SYS_wait]    sys_wait,
[SYS_pipe]    sys_pipe,
[SYS_read]    sys_read,
[SYS_kill]    sys_kill,
[SYS_exec]    sys_exec,
[SYS_fstat]   sys_fstat,
[SYS_chdir]   sys_chdir,
[SYS_dup]     sys_dup,
[SYS_getpid]  sys_getpid,
[SYS_sbrk]    sys_sbrk,
[SYS_pause]   sys_pause,
[SYS_uptime]  sys_uptime,
[SYS_open]    sys_open,
[SYS_write]   sys_write,
[SYS_mknod]   sys_mknod,
[SYS_unlink]  sys_unlink,
[SYS_link]    sys_link,
[SYS_mkdir]   sys_mkdir,
[SYS_close]   sys_close,
[SYS_symlink] sys_symlink,
[SYS_trace]     sys_trace,
[SYS_sysinfo]   sys_sysinfo,
[SYS_interpose] sys_interpose,
[SYS_sigalarm]  sys_sigalarm,
[SYS_sigreturn] sys_sigreturn,
[SYS_pgpte]     sys_pgpte,
[SYS_vmprint]   sys_vmprint,
[SYS_pgaccess]  sys_pgaccess,
[SYS_superconf] sys_superconf,
[SYS_backtrace] sys_backtrace,
[SYS_timerinfo] sys_timerinfo,
[SYS_getlevel]  sys_getlevel,
[SYS_procdump]  sys_procdump,
[SYS_cpuinfo]   sys_cpuinfo,
[SYS_lstat]     sys_lstat,
};

// Names used by the systrace tool.  Keep in sync with syscall.h.
static char *syscall_names[] = {
[SYS_fork]    "fork",
[SYS_exit]    "exit",
[SYS_wait]    "wait",
[SYS_pipe]    "pipe",
[SYS_read]    "read",
[SYS_kill]    "kill",
[SYS_exec]    "exec",
[SYS_fstat]   "fstat",
[SYS_chdir]   "chdir",
[SYS_dup]     "dup",
[SYS_getpid]  "getpid",
[SYS_sbrk]    "sbrk",
[SYS_pause]   "pause",
[SYS_uptime]  "uptime",
[SYS_open]    "open",
[SYS_write]   "write",
[SYS_mknod]   "mknod",
[SYS_unlink]  "unlink",
[SYS_link]    "link",
[SYS_mkdir]   "mkdir",
[SYS_close]   "close",
[SYS_symlink] "symlink",
[SYS_trace]     "trace",
[SYS_sysinfo]   "sysinfo",
[SYS_interpose] "interpose",
[SYS_sigalarm]  "sigalarm",
[SYS_sigreturn] "sigreturn",
[SYS_pgpte]     "pgpte",
[SYS_vmprint]   "vmprint",
[SYS_pgaccess]  "pgaccess",
[SYS_superconf] "superconf",
[SYS_backtrace] "backtrace",
[SYS_timerinfo] "timerinfo",
[SYS_getlevel]  "getlevel",
[SYS_procdump]  "procdump",
[SYS_cpuinfo]   "cpuinfo",
[SYS_lstat]     "lstat",
};

// Return 1 if the sandbox allows this call.  A call is denied if
// its bit is set in sandbox_mask.  Additionally, when a path
// whitelist is configured, open() may only use paths below it.
static int
sandbox_allows(struct proc *p, int num)
{
  if(num >= 0 && num < 64 && (p->sandbox_mask & (1ULL << num)))
    return 0;

  if(num == SYS_open && p->sandbox_path[0] != 0 &&
     strcmp(p->sandbox_path, "-") != 0){
    char path[MAXPATH];
    int n = strlen(p->sandbox_path);

    if(argstr(0, path, MAXPATH) < 0)
      return 0;
    if(strncmp(path, p->sandbox_path, n) != 0)
      return 0;
  }
  return 1;
}

void
syscall(void)
{
  int num;
  struct proc *p = myproc();

  num = p->trapframe->a7;
  if(num <= 0 || num >= NELEM(syscalls) || syscalls[num] == 0) {
    printf("%d %s: unknown sys call %d\n",
            p->pid, p->name, num);
    p->trapframe->a0 = -1;
    return;
  }

  if(!sandbox_allows(p, num)){
    p->trapframe->a0 = -1;
    if(num < 64 && (p->trace_mask & (1ULL << num)))
      printf("%d: syscall %s -> -1 (sandbox)\n", p->pid,
             syscall_names[num] ? syscall_names[num] : "?");
    return;
  }

  // Use num to lookup the system call function for num, call it,
  // and store its return value in p->trapframe->a0.
  p->trapframe->a0 = syscalls[num]();

  if(num < 64 && (p->trace_mask & (1ULL << num)))
    printf("%d: syscall %s -> %d\n", p->pid,
           syscall_names[num] ? syscall_names[num] : "?",
           (int)p->trapframe->a0);
}
