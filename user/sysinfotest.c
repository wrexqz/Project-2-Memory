//
// Tests for the sysinfo system call.
//

#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/fcntl.h"
#include "kernel/param.h"
#include "kernel/sysinfo.h"
#include "user/user.h"

#define ST_SLEEPING 2
#define ST_ZOMBIE   5
#define ST_RUNNING  4

static struct sysinfo si; // too big for the user stack, so keep it global
static int npass = 0;
static int nfail = 0;

static void
check(int cond, char *what)
{
  if (cond) {
    npass++;
    printf("  PASS: %s\n", what);
  } else {
    nfail++;
    printf("  FAIL: %s\n", what);
  }
}

// Take a fresh snapshot. Returns the result of sysinfo().
static int
take(void)
{
  return sysinfo(&si);
}

// Index in si.procs[] of the process with this pid, or -1.
static int
find_proc(int pid)
{
  for (int i = 0; i < si.nprocs; i++)
    if (si.procs[i].pid == pid)
      return i;
  return -1;
}

// Index in si.files[] of the open file with this id, or -1.
static int
find_file(int id)
{
  for (int i = 0; i < si.nfiles; i++)
    if (si.files[i].id == id)
      return i;
  return -1;
}

// The file id that fd of process pid refers to, or -1.
static int
fd_file_id(int pid, int fd)
{
  int i = find_proc(pid);
  if (i < 0)
    return -1;
  for (int k = 0; k < si.procs[i].nfiles; k++)
    if (si.procs[i].fds[k] == fd)
      return si.procs[i].fileids[k];
  return -1;
}

// Number of fds in all processes that refer to file id.
static int
count_fds(int id)
{
  int n = 0;
  for (int j = 0; j < si.nprocs; j++)
    for (int q = 0; q < si.procs[j].nfiles; q++)
      if (si.procs[j].fileids[q] == id)
        n++;
  return n;
}

// Is pid in the holder list of file entry f?
static int
holds_pid(struct sysinfo_file *f, int pid)
{
  for (int i = 0; i < f->nprocs; i++)
    if (f->pids[i] == pid)
      return 1;
  return 0;
}

// Poll sysinfo until pid is in state st (up to ~100 ticks).
static int
wait_for_state(int pid, int st)
{
  for (int t = 0; t < 100; t++) {
    if (take() == 0) {
      int i = find_proc(pid);
      if (i >= 0 && si.procs[i].state == st)
        return 1;
    }
    pause(1);
  }
  return 0;
}

// For every open file: ref equals the number of fds pointing to it, and
// nprocs equals the number of processes that have such an fd.
static int
consistent(void)
{
  int bad = 0;
  for (int k = 0; k < si.nfiles; k++) {
    int id = si.files[k].id;
    int holders = 0;
    for (int j = 0; j < si.nprocs; j++) {
      int has = 0;
      for (int q = 0; q < si.procs[j].nfiles; q++)
        if (si.procs[j].fileids[q] == id)
          has = 1;
      holders += has;
    }
    if (count_fds(id) != si.files[k].ref || holders != si.files[k].nprocs)
      bad++;
  }
  return bad == 0;
}

// Print the open-file table and the process table from the last take().
// Used to show the real contents of the snapshot, not only PASS/FAIL.
static const char *state_names[] = {
  "UNUSED", "USED", "SLEEPING", "RUNNABLE", "RUNNING", "ZOMBIE"
};

static void
dump(const char *title)
{
  printf("--- %s ---\n", title);
  printf("open files (%d):\n", si.nfiles);
  printf("  id type r w ref holder-pids\n");
  for (int k = 0; k < si.nfiles; k++) {
    struct sysinfo_file *f = &si.files[k];
    const char *t = f->type == SYSINFO_FD_PIPE ? "pipe" :
                    f->type == SYSINFO_FD_INODE ? "inode" :
                    f->type == SYSINFO_FD_DEVICE ? "device" : "?";
    printf("  %d %s %d %d %d", f->id, t, f->readable, f->writable, f->ref);
    for (int h = 0; h < f->nprocs; h++)
      printf(" %d", f->pids[h]);
    printf("\n");
  }
  printf("processes (%d):\n", si.nprocs);
  printf("  pid state ppid nsched fd:fileid\n");
  for (int k = 0; k < si.nprocs; k++) {
    struct sysinfo_proc *p = &si.procs[k];
    printf("  %d %s %d %d", p->pid, state_names[p->state], p->ppid, p->nsched);
    for (int j = 0; j < p->nfiles; j++)
      printf(" %d:%d", p->fds[j], p->fileids[j]);
    printf("\n");
  }
}

int
main(void)
{
  int fd, fd2, fd3, fd4, id, id2, k, i, pid, p[2];
  int base, base_procs, n, nsched1, nsched2;
  int fds[NOFILE + 5];
  int kids[5];
  char c;
  int mypid = getpid();

  printf("sysinfotest: start, pid %d\n", mypid);

  printf("T1: invalid pointers\n");
  // Not tested: sysinfo(0). Address 0 is mapped (it holds the program text),
  // and copyout() does not check PTE_W, so the kernel would overwrite it.
  check(sysinfo((struct sysinfo *)0x7fff0000) < 0,
        "sysinfo(unmapped address) returns -1");
  check(take() == 0, "sysinfo still works after bad calls");

  printf("T2: baseline snapshot\n");
  check(take() == 0, "sysinfo(&si) returns 0");
  dump("baseline: this process and its fds");
  check(si.nfiles >= 1 && si.nfiles <= NFILE, "console is listed (fd 0,1,2 share one struct file)");
  check(si.nprocs >= 2 && si.nprocs <= NPROC, "nprocs includes init and shell");
  i = find_proc(1);
  check(i >= 0 && si.procs[i].ppid == 0, "init (pid 1) is listed with ppid 0");
  i = find_proc(mypid);
  check(i >= 0, "this process is listed");
  check(i >= 0 && si.procs[i].state == ST_RUNNING, "this process is RUNNING");
  check(i >= 0 && si.procs[i].ppid != 0, "this process has a parent");
  check(i >= 0 && si.procs[i].nsched >= 1, "nsched >= 1 for this process");
  check(i >= 0 && si.procs[i].nfiles >= 3, "this process has fds 0,1,2");
  check(consistent(), "ref and nprocs match the fds of all processes");

  printf("T3: console entry\n");
  id = fd_file_id(mypid, 0);
  k = find_file(id);
  check(k >= 0 && si.files[k].type == SYSINFO_FD_DEVICE, "fd 0 is a device file");
  check(k >= 0 && si.files[k].readable && si.files[k].writable,
        "console is opened readable and writable");

  printf("T4: open one file\n");
  take();
  base = si.nfiles;
  fd = open("README", O_RDONLY);
  check(fd >= 0, "open README");
  take();
  check(si.nfiles == base + 1, "nfiles increases by 1");
  id = fd_file_id(mypid, fd);
  k = find_file(id);
  check(k >= 0 && si.files[k].type == SYSINFO_FD_INODE, "type is INODE");
  check(k >= 0 && si.files[k].readable == 1 && si.files[k].writable == 0,
        "mode is read-only");
  check(k >= 0 && si.files[k].ref == 1, "ref == 1");
  check(k >= 0 && si.files[k].nprocs == 1 && holds_pid(&si.files[k], mypid),
        "only this process is listed as holder");

  printf("T5: same file opened twice\n");
  fd2 = open("README", O_RDONLY);
  take();
  id2 = fd_file_id(mypid, fd2);
  check(id2 >= 0 && id2 != id, "second open gets a separate struct file");
  k = find_file(id2);
  check(k >= 0 && si.files[k].ref == 1, "second entry has ref == 1");

  printf("T6: dup shares the struct file\n");
  fd3 = dup(fd);
  take();
  k = find_file(id);
  check(fd_file_id(mypid, fd3) == id, "dup'ed fd points to the same file");
  check(k >= 0 && si.files[k].ref == 2, "ref == 2 after dup");
  check(k >= 0 && si.files[k].nprocs == 1, "still one holder process (not two)");
  close(fd3);
  take();
  k = find_file(id);
  check(k >= 0 && si.files[k].ref == 1, "ref back to 1 after close(dup)");

  printf("T7: close removes the entry\n");
  close(fd);
  take();
  check(find_file(id) < 0, "closed file no longer listed");
  check(consistent(), "ref and nprocs still consistent");
  close(fd2);
  take();
  check(si.nfiles == base, "nfiles back to the value before the opens");

  printf("T8: read/write mode\n");
  fd4 = open("sysinfotest.tmp", O_CREATE | O_RDWR);
  check(fd4 >= 0, "create sysinfotest.tmp");
  take();
  id = fd_file_id(mypid, fd4);
  k = find_file(id);
  check(k >= 0 && si.files[k].readable && si.files[k].writable,
        "O_RDWR gives readable and writable");
  close(fd4);
  unlink("sysinfotest.tmp");

  printf("T9: fork shares open files\n");
  if (pipe(p) < 0) {
    printf("  pipe failed\n");
    exit(1);
  }
  pid = fork();
  if (pid == 0) {
    close(p[1]);
    read(p[0], &c, 1); // blocks until the parent closes its write end
    exit(0);
  }
  check(wait_for_state(pid, ST_SLEEPING), "child is SLEEPING in read()");
  i = find_proc(pid);
  check(i >= 0 && si.procs[i].ppid == mypid, "child's ppid is this process");
  id = fd_file_id(mypid, p[0]);
  k = find_file(id);
  check(k >= 0 && si.files[k].type == SYSINFO_FD_PIPE, "pipe read end is type PIPE");
  check(k >= 0 && si.files[k].ref == 2 && si.files[k].nprocs == 2,
        "pipe read end: ref 2, shared with the child");
  check(k >= 0 && holds_pid(&si.files[k], pid), "child is listed as a holder");
  id2 = fd_file_id(mypid, p[1]);
  k = find_file(id2);
  check(k >= 0 && si.files[k].ref == 1 && si.files[k].nprocs == 1,
        "pipe write end: child closed its copy, so ref 1");
  check(consistent(), "ref and nprocs consistent with a child");
  dump("T9: parent and child share the pipe read end");
  close(p[1]);
  wait(0);
  close(p[0]);
  take();
  check(find_proc(pid) < 0, "child is gone after wait");

  printf("T10: zombie\n");
  pid = fork();
  if (pid == 0)
    exit(0);
  check(wait_for_state(pid, ST_ZOMBIE), "exited child is ZOMBIE before wait");
  i = find_proc(pid);
  check(i >= 0 && si.procs[i].nfiles == 0, "zombie holds no open files");
  wait(0);
  take();
  check(find_proc(pid) < 0, "zombie is removed after wait");

  printf("T11: several processes\n");
  take();
  base_procs = si.nprocs;
  if (pipe(p) < 0) {
    printf("  pipe failed\n");
    exit(1);
  }
  for (i = 0; i < 5; i++) {
    kids[i] = fork();
    if (kids[i] == 0) {
      close(p[1]);
      read(p[0], &c, 1);
      exit(0);
    }
  }
  n = 0;
  for (i = 0; i < 5; i++)
    if (wait_for_state(kids[i], ST_SLEEPING))
      n++;
  check(n == 5, "all 5 children reach SLEEPING");
  take();
  check(si.nprocs == base_procs + 5, "nprocs increases by 5");
  n = 0;
  for (i = 0; i < 5; i++) {
    int j = find_proc(kids[i]);
    if (j >= 0 && si.procs[j].ppid == mypid)
      n++;
  }
  check(n == 5, "all 5 children are listed with ppid = this process");
  check(consistent(), "ref and nprocs consistent with many children");
  dump("T11: parent and 5 sleeping children");
  close(p[1]);
  close(p[0]);
  for (i = 0; i < 5; i++)
    wait(0);
  take();
  check(si.nprocs == base_procs, "nprocs back to baseline after wait");

  printf("T12: many open files in one process\n");
  take();
  base = si.nfiles;
  for (n = 0; n < NOFILE + 5; n++) {
    fds[n] = open("README", O_RDONLY);
    if (fds[n] < 0)
      break;
  }
  check(n == NOFILE - 3, "process can open NOFILE files (fds 0,1,2 already used)");
  take();
  i = find_proc(mypid);
  check(i >= 0 && si.procs[i].nfiles == 3 + n, "this process lists all its fds");
  check(si.nfiles == base + n, "system nfiles grows by the number opened");
  for (i = 0; i < n; i++)
    close(fds[i]);
  take();
  check(si.nfiles == base, "all files freed after close");

  printf("T13: scheduling count grows\n");
  take();
  nsched1 = si.procs[find_proc(mypid)].nsched;
  for (i = 0; i < 5; i++)
    pause(1);
  take();
  nsched2 = si.procs[find_proc(mypid)].nsched;
  check(nsched2 > nsched1, "nsched increases after sleeping and waking");

  printf("T14: exit releases files\n");
    take();
    base = si.nfiles;
    pid = fork();
    if (pid == 0) {
      open("README", O_RDONLY);
      open("README", O_RDONLY);
      exit(0);
    }
    wait(0);
    take();
    check(si.nfiles == base, "files opened by a child are gone after it exits");


  printf("T15: Free memory decrease after fork()\n");
  
    uint64 before, during;

    pipe(p);                    
    take();
    before = si.freemem;

    pid = fork();
    if (pid == 0) {             
      close(p[1]);
      read(p[0], &c, 1);
      exit(0);
    }

    take();                     
    during = si.freemem;
    check(during < before, "free memory decreases after fork()");
    check(before - during >= 4096 * 3, "fork uses at least 3 pages (page table, trapframe, stack)");

    close(p[1]);                
    wait(0);
    take();
    check(si.freemem == before, "free memory restored after child exits and wait()");
    close(p[0]);
  

  printf("sysinfotest: %d passed, %d failed\n", npass, nfail);
  exit(nfail ? 1 : 0);
}
