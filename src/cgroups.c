#include "../include/container.h"

/* Write a string into a cgroup control file */
static int write_file(const char *path, const char *value)
{
    int     fd;
    ssize_t len = (ssize_t)strlen(value);

    fd = open(path, O_WRONLY);
    if (fd == -1) {
        perror(path);
        return (-1);
    }
    if (write(fd, value, len) != len) {
        perror(path);
        close(fd);
        return (-1);
    }
    close(fd);
    return (0);
}

/* Create the cgroup folder and write the limits into it */
int cgroup_create(t_config *config)
{
    /* creating a folder in /sys/fs/cgroup = creating a cgroup;
     * the kernel fills it with control files automatically */
    if (mkdir(CGROUP_PATH, 0755) == -1 && errno != EEXIST) {
        perror("mkdir " CGROUP_PATH);
        return (-1);
    }
    if (write_file(CGROUP_PATH "/memory.max", config->mem_limit) == -1
        || write_file(CGROUP_PATH "/pids.max", config->pids_limit) == -1) {
        fprintf(stderr, "hint: the memory/pids controllers may not be enabled:\n"
            "  cat /sys/fs/cgroup/cgroup.subtree_control\n");
        cgroup_remove();
        return (-1);
    }
    /* no swap: otherwise a memory hog gets swapped instead of killed (ignore if absent) */
    {
        int fd = open(CGROUP_PATH "/memory.swap.max", O_WRONLY);
        if (fd != -1) {
            if (write(fd, "0", 1) != 1)
                perror("memory.swap.max");
            close(fd);
        }
    }
    return (0);
}

/* Move a process into the cgroup: write its (host) PID to cgroup.procs */
int cgroup_add_pid(pid_t pid)
{
    char buf[32];

    snprintf(buf, sizeof(buf), "%d", pid);
    return (write_file(CGROUP_PATH "/cgroup.procs", buf));
}

/* Remove the cgroup: only possible once it contains no process */
void cgroup_remove(void)
{
    if (rmdir(CGROUP_PATH) == -1 && errno != ENOENT)
        perror("rmdir " CGROUP_PATH);
}