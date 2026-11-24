//
// sysinfo system call: report open files and processes.
//

#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "fs.h"
#include "spinlock.h"
#include "sleeplock.h"
#include "file.h"
#include "proc.h"
#include "sysinfo.h"

extern struct proc proc[NPROC];   // defined in proc.c
extern struct spinlock wait_lock; // defined in proc.c

// Locking: every lock (ftable.lock, wait_lock, p->lock) is taken and
// released on its own, never nested, so this cannot deadlock. The result
// is a snapshot: the system can change while it is being collected.
//
// struct sysinfo is too big for the kernel stack (one 4 KB page), so each
// entry is copied to user space as soon as it has been collected.
uint64
sys_sysinfo(void)
{
  struct proc *p = myproc();
  uint64 addr;
  int nfiles = 0, nprocs = 0;
  uint64 freemem = countfreeMem();

  argaddr(0, &addr);

  // Open files.
  for (int i = 0; i < NFILE; i++) {
    struct file f;
    struct sysinfo_file sf;

    if (!fileinfo(i, &f))
      continue;

    memset(&sf, 0, sizeof(sf));
    sf.id = i;
    sf.type = f.type;
    sf.readable = f.readable;
    sf.writable = f.writable;
    sf.ref = f.ref;
    sf.nprocs = 0;

    // Find the processes holding an fd to slot i.
    for (int j = 0; j < NPROC; j++) {
      struct proc *pp = &proc[j];
      int holds = 0;
      int pid = 0;

      acquire(&pp->lock);
      if (pp->state != UNUSED) {
        pid = pp->pid;
        for (int fd = 0; fd < NOFILE; fd++) {
          struct file *pf = pp->ofile[fd];
          if (pf && fileindex(pf) == i) {
            holds = 1;
            break;
          }
        }
      }
      release(&pp->lock);

      if (holds && sf.nprocs < NPROC)
        sf.pids[sf.nprocs++] = pid;
    }

    if (copyout(p->pagetable, p->sz,
                addr + __builtin_offsetof(struct sysinfo, files) +
                  nfiles * sizeof(struct sysinfo_file),
                (char *)&sf, sizeof(sf)) < 0)
      return -1;
    nfiles++;
  }

  // Processes.
  for (int j = 0; j < NPROC; j++) {
    struct proc *pp = &proc[j];
    struct sysinfo_proc sp;
    struct proc *parent;
    int ppid = 0;
    int valid = 0;

    memset(&sp, 0, sizeof(sp));

    acquire(&wait_lock);
    parent = pp->parent;
    if (parent)
      ppid = parent->pid;
    release(&wait_lock);

    acquire(&pp->lock);
    if (pp->state != UNUSED) {
      valid = 1;
      sp.pid = pp->pid;
      sp.state = pp->state;
      sp.ppid = ppid;
      sp.nsched = pp->nsched;
      sp.nfiles = 0;
      for (int fd = 0; fd < NOFILE; fd++) {
        struct file *pf = pp->ofile[fd];
        if (pf) {
          sp.fds[sp.nfiles] = fd;
          sp.fileids[sp.nfiles] = fileindex(pf);
          sp.nfiles++;
        }
      }
    }
    release(&pp->lock);

    if (!valid)
      continue;

    if (copyout(p->pagetable, p->sz,
                addr + __builtin_offsetof(struct sysinfo, procs) +
                  nprocs * sizeof(struct sysinfo_proc),
                (char *)&sp, sizeof(sp)) < 0)
      return -1;
    nprocs++;
  }

  // Counts go last, so the user never sees a count that is larger than
  // the number of entries that were copied.
  if (copyout(p->pagetable, p->sz, addr + __builtin_offsetof(struct sysinfo, nfiles),
              (char *)&nfiles, sizeof(nfiles)) < 0)
    return -1;
  if (copyout(p->pagetable, p->sz, addr + __builtin_offsetof(struct sysinfo, nprocs),
              (char *)&nprocs, sizeof(nprocs)) < 0)
    return -1;
  if (copyout(p->pagetable, p->sz, addr + __builtin_offsetof(struct sysinfo, freemem), 
              (char *)&freemem, sizeof(freemem)) < 0)
    return -1;

  return 0;
}
