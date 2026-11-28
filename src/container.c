#include "../include/container.h"

/* Turn the child's wait status into an exit code, Docker-style */
static int report_status(int status)
{
    if (WIFEXITED(status)) {
        printf("container exited with status %d\n", WEXITSTATUS(status));
        return (WEXITSTATUS(status));
    }
    if (WIFSIGNALED(status)) {
        printf("container killed by signal %d%s\n", WTERMSIG(status),
            WTERMSIG(status) == SIGKILL ? " (SIGKILL: e.g. memory limit / OOM killer)" : "");
        return (128 + WTERMSIG(status));     /* 137 = 128 + SIGKILL, like Docker */
    }
    return (1);
}

/* If setup fails after clone(): kill the waiting child and collect it (no zombie) */
static int abort_child(pid_t pid, char *stack)
{
    kill(pid, SIGKILL);
    waitpid(pid, NULL, 0);
    free(stack);
    cgroup_remove();
    return (1);
}

int start_process(t_config *config)
{
    /* CLONE_NEWNS is CRITICAL: without it, setup_rootfs() acts on the whole host */
    int     flags = CLONE_NEWUTS | CLONE_NEWPID | CLONE_NEWNS | SIGCHLD;
    char    *stack;
    pid_t   pid;
    int     status;

    /* 1. cgroup with the limits, BEFORE the child exists */
    if (cgroup_create(config) == -1)
        return (1);

    /* 2. sync pipe: the child will wait on it until the parent says "go" */
    if (pipe(config->sync_fd) == -1) {
        perror("pipe");
        cgroup_remove();
        return (1);
    }

    stack = malloc(STACK_SIZE);
    if (!stack) {
        perror("malloc");
        cgroup_remove();
        return (1);
    }

    fflush(stdout);   /* don't let the child inherit unflushed output */

    /* 3. create the child in new namespaces; it gets the config via clone's arg */
    pid = clone(entrypoint, stack + STACK_SIZE, flags, config);
    if (pid == -1) {
        perror("clone");
        free(stack);
        cgroup_remove();
        return (1);
    }
    close(config->sync_fd[0]);   /* the parent only writes */

    /* 4. put the child in the cgroup WHILE IT'S STILL WAITING,
     *    so its limits apply before it runs anything */
    if (cgroup_add_pid(pid) == -1) {
        close(config->sync_fd[1]);       /* closing without writing = "abort" */
        return (abort_child(pid, stack));
    }

    /* 5. "go": the child can now set itself up and exec */
    if (write(config->sync_fd[1], "1", 1) != 1) {
        perror("write sync");
        close(config->sync_fd[1]);
        return (abort_child(pid, stack));
    }
    close(config->sync_fd[1]);

    /* 6. wait for the container to end */
    if (waitpid(pid, &status, 0) == -1) {
        perror("waitpid");
        free(stack);
        cgroup_remove();
        return (1);
    }
    free(stack);

    /* 7. cleanup: the cgroup can only be removed once it has no processes */
    cgroup_remove();
    return (report_status(status));
}