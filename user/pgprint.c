#include "kernel/types.h"
#include "user/user.h"

int
main(int argc, char* argv[])
{
    if (argc < 2){
        fprintf(2, "usage: pgprint prog [args]\n");
        exit(1);
    }
    pgprint(1);
    exec(argv[1], argv + 1);
    printf("exec failed\n");
    exit(1);
}