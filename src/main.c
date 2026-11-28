#include "../include/container.h"

int main(int ac, char *argv[])
{
    static char *default_cmd[] = {"/bin/sh", NULL};
    t_config    config;

    memset(&config, 0, sizeof(config));
    config.rootfs = ROOTFS;
    config.hostname = CONTAINER_HOSTNAME;
    config.argv = (ac > 1) ? &argv[1] : default_cmd;   /* ./container ls -la → runs "ls -la" */
    config.mem_limit = MEM_LIMIT;
    config.pids_limit = PIDS_LIMIT;

    return (start_process(&config));
}