#ifndef CONTAINER_H
# define CONTAINER_H

# define _GNU_SOURCE
# include <errno.h>
# include <fcntl.h>         /* open */
# include <limits.h>        /* PATH_MAX */
# include <sched.h>         /* clone, CLONE_* */
# include <signal.h>        /* SIGCHLD, kill */
# include <stdio.h>
# include <stdlib.h>
# include <string.h>
# include <sys/mount.h>     /* mount, umount2, MS_*, MNT_DETACH */
# include <sys/stat.h>      /* mkdir */
# include <sys/syscall.h>   /* SYS_pivot_root */
# include <sys/wait.h>      /* waitpid, WIFEXITED... */
# include <unistd.h>

# define STACK_SIZE         (1024 * 1024)
# define CONTAINER_HOSTNAME "minicontainer"
# define ROOTFS             "<realpath>"  /* ← realpath rootfs */
# define CGROUP_PATH        "/sys/fs/cgroup/minicontainer"
# define MEM_LIMIT          "100M"   /* written to memory.max (the kernel accepts K/M/G) */
# define PIDS_LIMIT         "20"     /* written to pids.max */

typedef struct s_config
{
    char    *rootfs;
    char    *hostname;
    char    **argv;         /* command + args, NULL-terminated */
    char    *mem_limit;
    char    *pids_limit;
    int     sync_fd[2];     /* pipe: [0] = read end (child), [1] = write end (parent) */
}   t_config;

/* container.c */
int     start_process(t_config *config);
/* child.c */
int     entrypoint(void *arg);
/* mounts.c */
int     setup_rootfs(const char *rootfs);
/* cgroups.c */
int     cgroup_create(t_config *config);
int     cgroup_add_pid(pid_t pid);
void    cgroup_remove(void);

#endif