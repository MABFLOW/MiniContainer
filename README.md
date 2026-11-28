# minicontainer

A minimal container runtime written in C, built from scratch to understand what tools like Docker and runc actually do under the hood.

It uses the same Linux kernel features real container runtimes rely on: **namespaces**, **pivot_root** and **cgroups v2**. No Docker, no libraries, just system calls.

> This is a learning project, not a production runtime. See [Limitations](#limitations).

---

## What it does

When you run `minicontainer`, your command starts inside an isolated environment:

| Isolation | Kernel feature | What the process sees |
|---|---|---|
| Hostname | UTS namespace (`CLONE_NEWUTS`) | its own hostname: `minicontainer` |
| Processes | PID namespace (`CLONE_NEWPID`) | it is **PID 1**; host processes are invisible |
| Filesystem | mount namespace (`CLONE_NEWNS`) + `pivot_root` | a full Debian root filesystem, with no path back to the host's files |
| Process info | a fresh `procfs` mounted inside | `/proc` lists only the container's processes |
| Resources | cgroups v2 | memory and number-of-processes limits |

```
host                                  inside the container
$ hostname        → mylaptop          # hostname         → minicontainer
$ echo $$         → 48213             # echo $$          → 1
$ cat /etc/os-release → Ubuntu        # cat /etc/os-release → Debian 12
```

---

## How it works

```
PARENT (host)                                   CHILD (new UTS + PID + mount namespaces)
1. create /sys/fs/cgroup/minicontainer
   memory.max = 100M, pids.max = 20
2. pipe()
3. clone(entrypoint, ..., config) ────────────▶ wait on the pipe
4. write the child's PID → cgroup.procs
5. write "go" to the pipe ────────────────────▶ sethostname
                                                make all mounts private
                                                bind-mount rootfs, pivot_root
                                                mount a new /proc
                                                detach the old root
                                                execvp(command) → PID 1
6. waitpid ◀───────────────────────────────── the command exits (or is killed)
7. remove the cgroup, report how it ended
```

### Key design points

- **`clone()` with a separate stack.** The child starts in a new function (`entrypoint`) with its own stack. The stack grows downward, so `clone()` receives the *top* of the allocated block.
- **A sync pipe.** The child waits until the parent has placed it in the cgroup, so the limits apply *before* the user's command runs. If the parent closes the pipe without writing, the child aborts.
- **Mounts are made private first.** On systemd hosts `/` is a *shared* mount; without `MS_REC | MS_PRIVATE`, mounts made in the container propagate back to the host (see [Lessons learned](#lessons-learned)).
- **`pivot_root`, not `chroot`.** `pivot_root` moves the whole root mount, and once the old root is unmounted there is no path back to the host's filesystem. `chroot` only changes path lookups and can be escaped.
- **`execvp()` last.** All isolation is set up first; then the setup code is *replaced* by the user's command, which keeps PID 1 and inherits every namespace and limit.
- **All-or-nothing setup.** If any step fails, the container exits with status 1. It never starts a command without full isolation.
- **Docker-style exit codes.** A container killed by a signal returns `128 + signal` (e.g. `137` for SIGKILL from the OOM killer).

---

## Project structure

```
.
├── Makefile
├── include/container.h   # config struct, constants, prototypes
└── src/
    ├── main.c            # defaults → config → start_process
    ├── container.c       # parent: cgroup, clone, sync pipe, wait, cleanup
    ├── child.c           # child: wait for "go", hostname, rootfs, exec
    ├── mounts.c          # private mounts, pivot_root, /proc, old root
    └── cgroups.c         # create cgroup, set limits, add PID, remove
```

---

## Requirements

- **Linux** with a real kernel: a VM, or **WSL 2** (not WSL 1)
- **root** privileges (`sudo`)
- **cgroups v2** mounted at `/sys/fs/cgroup`, with the `memory` and `pids` controllers enabled
- `gcc` and `make`
- Docker (only to create the root filesystem, see below)

> ⚠️ **Run it in a VM or WSL 2, not on your main system.** It performs mounts and cgroup operations as root. A bug in this kind of code can affect the whole machine it runs on (see [Lessons learned](#lessons-learned)).

Check cgroups v2:
```bash
mount | grep cgroup2                          # cgroup2 on /sys/fs/cgroup
cat /sys/fs/cgroup/cgroup.subtree_control     # must include: memory pids
```

---

## Setup

**1. Create a root filesystem** from a Debian image:
```bash
mkdir rootfs
sudo docker export "$(sudo docker create debian:bookworm)" | sudo tar -x -C rootfs
```
`docker export` flattens all of the image's layers into a single tar archive, which is unpacked into a plain folder.

**2. Set its absolute path** in `include/container.h`:
```bash
realpath rootfs
```
```c
# define ROOTFS "/absolute/path/to/rootfs"
```

**3. Build:**
```bash
make
```

---

## Usage

```bash
sudo ./container                          # interactive shell (/bin/sh) inside the container
sudo ./container cat /etc/os-release      # run a single command
```

Defaults are set in `include/container.h`:

| Setting | Default |
|---|---|
| hostname | `minicontainer` |
| command | `/bin/sh` |
| memory limit | `100M` |
| process limit | `20` |

---

## Verifying the isolation

Inside the container:
```sh
hostname                  # minicontainer
cat /etc/os-release       # Debian 12 (bookworm): the rootfs, not the host
ls /home                  # empty: the host's files are not visible
ls /.oldroot              # No such file or directory: the old root was detached
echo $$                   # 1
ls /proc | grep -E '^[0-9]+$'   # only the container's PIDs
```

After `exit`, on the host:
```bash
ls /sys/fs/cgroup/minicontainer   # No such file or directory: cgroup cleaned up
ls rootfs/                        # no .oldroot left behind
ps aux | head -3                  # host processes unaffected
```

### Testing the limits

Memory (the string doubles until it exceeds 100 MB):
```bash
sudo ./container sh -c 'a=x; while true; do a="$a$a"; done'; echo "exit=$?"
# expected: container killed by signal 9 → exit=137
```

Processes (tries to start 40, the limit is 20):
```bash
sudo ./container sh -c 'for i in $(seq 1 40); do sleep 30 & done; wait'
# expected: "Cannot fork" / "Resource temporarily unavailable"
```

While a container runs, its limits are visible from the host:
```bash
cat /sys/fs/cgroup/minicontainer/memory.max     # 104857600
cat /sys/fs/cgroup/minicontainer/pids.max       # 20
cat /sys/fs/cgroup/minicontainer/cgroup.procs   # the container's processes (host PIDs)
```

---

## Lessons learned

**Mount propagation.** In an early version, `/proc` was mounted *before* the mounts were made private. Because `/` is a shared mount on systemd systems, the new procfs propagated to the host and covered its real `/proc`. On the host, `/proc` then showed only the (finished) container's processes: desktop icons disappeared and applications refused to start. A reboot restored everything, since mounts live only in memory.

The fix is a single line, run before any other mount:
```c
mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL);
```
`CLONE_NEWNS` gives the child a *copy* of the mount table, but shared mounts stay linked to the host's. Only making them private makes the copy truly independent.

**Silent failures are worse than crashes.** A version that ignored the return value of the rootfs setup started a shell anyway, on the host's filesystem, looking like a working container with no isolation at all. Every setup step is now checked, and any failure stops the container.

**A container is just a process.** Same kernel, same scheduler. The isolation is entirely in what the kernel lets the process *see* (namespaces) and *use* (cgroups). Inside, the shell is PID 1 and its parent is reported as `0`, because the real parent lives outside the namespace it can see.

---

## Limitations

Compared to Docker or runc, minicontainer does **not**:

- use image layers or a copy-on-write filesystem: the rootfs is a plain folder, so changes made inside the container are permanent
- create a network namespace: the container shares the host's network
- use a user namespace: it requires root
- drop capabilities or apply seccomp filters
- set up `/dev` (beyond what the rootfs provides) or `/sys`
- allocate a pseudo-terminal: an interactive shell may print `Cannot set tty process group` on exit, because the terminal's original process group lives outside the container's PID namespace
- support multiple containers at once (the cgroup name is fixed)
- parse command-line options (configuration is set in the header)

---

## Roadmap

- [ ] CPU limit (`cpu.max`)
- [ ] Minimal `/dev` (`tmpfs` + `null`, `zero`, `tty`, ...)
- [ ] Network namespace with a veth pair
- [ ] User namespace (rootless containers)
- [ ] Capabilities and seccomp
- [ ] `exec` into a running container with `setns()`
- [ ] Command-line options (`--rootfs`, `--mem`, `--pids`, ...)

---

## Resources

- Liz Rice, *Containers From Scratch* (GOTO 2018): https://www.youtube.com/watch?v=8fi7uSYlOdc
- `man 7 namespaces`, `man 7 mount_namespaces`, `man 7 cgroups`
- `man 2 clone`, `man 2 pivot_root`, `man 2 mount`
- Michael Kerrisk, *Namespaces in operation* (LWN.net article series)
- Linux kernel documentation, *Control Group v2*

