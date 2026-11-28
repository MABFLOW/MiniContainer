#include "../include/container.h"

int setup_rootfs(const char *rootfs)
{
    char old_root[PATH_MAX];

    if (snprintf(old_root, sizeof(old_root), "%s/.oldroot", rootfs) >= (int)sizeof(old_root)) {
        fprintf(stderr, "rootfs path too long\n");
        return (-1);
    }

    /* 1. make every mount private: nothing we mount can propagate to the host.
     *    MUST be first (this is what broke the desktop when it was missing). */
    if (mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL) == -1) {
        perror("mount private");
        return (-1);
    }
    /* 2. pivot_root requires the new root to be a mount point: bind it onto itself */
    if (mount(rootfs, rootfs, NULL, MS_BIND | MS_REC, NULL) == -1) {
        perror("bind mount rootfs");
        return (-1);
    }
    /* 3. folder that receives the old root (may be left over from a crashed run) */
    if (mkdir(old_root, 0700) == -1 && errno != EEXIST) {
        perror("mkdir oldroot");
        return (-1);
    }
    /* 4. swap roots: rootfs becomes "/", the host's "/" moves to /.oldroot */
    if (syscall(SYS_pivot_root, rootfs, old_root) == -1) {
        perror("pivot_root");
        return (-1);
    }
    /* 5. our working directory still points into the old tree */
    if (chdir("/") == -1) {
        perror("chdir /");
        return (-1);
    }
    /* 6. fresh /proc from inside our PID namespace: ps shows only our processes */
    if (mount("proc", "/proc", "proc", 0, NULL) == -1) {
        perror("mount proc");
        return (-1);
    }
    /* 7. detach the host's filesystem: no path back to it remains */
    if (umount2("/.oldroot", MNT_DETACH) == -1) {
        perror("umount oldroot");
        return (-1);
    }
    /* 8. remove the now-empty folder */
    if (rmdir("/.oldroot") == -1) {
        perror("rmdir oldroot");
        return (-1);
    }
    return (0);
}