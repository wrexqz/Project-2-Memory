//
// Tests for the pgaccess system call.
//

#include "kernel/types.h"
#include "user/user.h"
#include "kernel/riscv.h"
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

int 
main (void)
{
    
    uint64 mask = 0;
    int npages = 64;
    char* base = sbrk(npages * 4096);
    if(base == (char *)-1) { 
        printf("sbrk failed\n"); 
        exit(1); 
    }
    int mypid = getpid();

    printf("pgaccesstest: start, pid %d\n", mypid);

    printf("T1: write specific pages: page 1 and page 3\n");
    base[1 * 4096] = 1;
    base[3 * 4096] = 2;
    pgaccess((uint64)base, npages, (uint64)&mask);
    check(mask == ((1UL << 1) | (1UL << 3)), "only bit 1 and 3 on");


    printf("T2: call pgaccess() after T1, so Bit A must be cleared\n");
    pgaccess((uint64)base, npages, (uint64)&mask);
    check(mask == 0UL, "Bit A have been cleared");


    printf("T3: write page 2 10 times\n");
    for (int i = 0; i < 10; i++){
        base[2 * 4096] = i;
    }
    pgaccess((uint64)base, npages, (uint64)&mask);
    check(mask == (1UL << 2), "bit 2 still on");


    printf("T4: wrong npages arguments (=100)\n");
    check(pgaccess((uint64)base, 100, (uint64)&mask) == -1, "pgaccess() return -1");


    printf("T5: wrong va (va >= MAXVA)\n");
    check(pgaccess((uint64)MAXVA, npages, (uint64)&mask) == -1, "pgaccess() return -1, kernel not panic");


    printf("T6: TLB test\n");
    base[5 * 4096] = 5;
    pgaccess((uint64)base, npages, (uint64)&mask);
    check(mask == (1UL << 5), "bit 5 on after write page 5");
    pgaccess((uint64)base, npages, (uint64)&mask);
    check(mask == 0UL, "bit 5 off after pgaccess()");
    base[5 * 4096] = 5;
    pgaccess((uint64)base, npages, (uint64)&mask);
    check(mask == (1UL << 5), "bit 5 on again after write page 5");


    printf("T7: fork - each process has its own bit A\n");
    pgaccess((uint64)base, npages, (uint64)&mask);   // clear A bits before fork
    int pid = fork();
    if (pid < 0) {
        printf("fork failed\n");
        exit(1);
    }
    if (pid == 0) {
        // child: touch page 7, must see only page 7
        base[7 * 4096] = 1;
        pgaccess((uint64)base, npages, (uint64)&mask);
        exit(mask == (1UL << 7) ? 0 : 1);
    }
    // parent: touch page 9
    base[9 * 4096] = 1;
    int status;
    wait(&status);
    check(status == 0, "child sees only its own page 7, not parent's page 9");
    pgaccess((uint64)base, npages, (uint64)&mask);
    check(mask == (1UL << 9), "parent sees only its own page 9, not child's page 7");

    printf("pgaccesstest: %d passed, %d failed\n", npass, nfail);
    exit(nfail ? 1 : 0);

}