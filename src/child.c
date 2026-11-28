#include "../include/container.h"

int entrypoint(void *arg)
{
    t_config *config = (t_config *)arg;
    char     go;

    /* 1. wait for the parent's "go" (it's putting us in the cgroup meanwhile) */
    close(config->sync_fd[1]);                 /* the child only reads */
    if (read(config->sync_fd[0], &go, 1) != 1) {
        /* 0 bytes = the parent closed the pipe without "go" → abort */
        fprintf(stderr, "container: setup aborted by parent\n");
        return (1);
    }
    close(config->sync_fd[0]);

    /* 2. own hostname (UTS namespace) */
    if (sethostname(config->hostname, strlen(config->hostname)) == -1) {
        perror("sethostname");
        return (1);
    }

    /* 3. own filesystem + /proc (mount namespace). Failure → NO shell */
    if (setup_rootfs(config->rootfs) == -1)
        return (1);

    /* 4. become the user's program, still PID 1, still in the cgroup */
    fflush(stdout);
    execvp(config->argv[0], config->argv);
    perror("execvp");                          /* only reached if exec failed */
    return (1);
}