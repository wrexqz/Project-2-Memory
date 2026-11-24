#ifndef _SYSINFO_H_
#define _SYSINFO_H_

#include "param.h"

// Values of sysinfo_file.type. They match the enum in file.h.
#define SYSINFO_FD_PIPE   1
#define SYSINFO_FD_INODE  2
#define SYSINFO_FD_DEVICE 3

// One open file: one slot of ftable.file[] with ref > 0.
struct sysinfo_file {
  int id;              // slot index in ftable.file[]; sysinfo_proc.fileids refers to it
  int type;            // SYSINFO_FD_*
  int readable;        // 1 if opened for reading
  int writable;        // 1 if opened for writing
  int ref;             // number of fds, in all processes, that point to this file
  int nprocs;          // number of processes holding at least one fd to it
  int pids[NPROC];     // pids of those processes (first nprocs entries are valid)
};

// One process whose state is not UNUSED.
struct sysinfo_proc {
  int pid;
  int state;           // enum procstate: 0=UNUSED 1=USED 2=SLEEPING 3=RUNNABLE 4=RUNNING 5=ZOMBIE
  int ppid;            // parent's pid, 0 if it has no parent
  int nsched;          // number of times scheduler() has run this process
  int nfiles;          // number of open fds (first nfiles entries of fds/fileids are valid)
  int fds[NOFILE];     // open fd numbers
  int fileids[NOFILE]; // for each fds[k], the id of the struct file it refers to
};

// Filled in by sysinfo(). The first nfiles entries of files[] and the
// first nprocs entries of procs[] are valid.
struct sysinfo {
  int nfiles;
  struct sysinfo_file files[NFILE];
  int nprocs;
  struct sysinfo_proc procs[NPROC];
  uint64 freemem;
};



#endif
