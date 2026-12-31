# The sandbox

`ft-mcp --sandbox` holds the server, and every program its tools start, to one project. A test or a script that a model
wrote then cannot read your keys, delete your other work or send anything over the network. The Linux kernel enforces
it, with Landlock for files and seccomp for system calls, whatever language the program is written in. It needs no
root, no container and no configuration.

The sandbox has tests of its own, but no independent security review yet.

```sh
claude mcp add --scope user ftmcp -- ~/.local/bin/ft-mcp --sandbox
```

The sandbox covers the tools of `ft-mcp` only. Claude Code's own Bash and Edit run outside of it, and so do hooks.
Together with `leanft on` a session has no shell of its own and works through ft; see [LEANFT.md](LEANFT.md).

## Options

    ft-mcp --sandbox [<folder>] [--read <path>]... [--write <path>]... [--network]

| Option | What it does |
|---|---|
| `--sandbox <folder>` | The project. Without a folder it is the one the server is started in, which is the folder of the session |
| `--read <path>` | One more folder or file to read, and to run programs from |
| `--write <path>` | One more folder or file to read and write |
| `--network` | Allows IP connections, and serves `ft_http`, `ft_dns`, `ft_tls` and `ft_reach` |

A path may begin with `~/`. The server does not start when an option is misspelled, when a path does not exist, or when
the project would be `/`, your home folder or a folder above it, or when `--sandbox` is given twice. The client is told
why.

## What a program inside can use

- **Read and write**: the project, and a temporary folder made for this server. `TMPDIR` names it, and it is removed
  when the server ends. `/dev/null` and the like work as usual.
- **Read and run**: `/usr`, `/bin`, `/sbin`, `/lib*`, `/etc`, `/opt`, `/snap`, `/proc`, the parts of `/sys` that
  describe the processors and memory limits, and the stores of Nix and Guix.
- **Read and run**: the folders on your `PATH`. When one is named `bin`, the folders `lib`, `lib64`, `libexec` and
  `include` beside it are included, unless they are directly in your home folder.
- **Read**: four files of git (`~/.gitconfig`, and `config`, `ignore` and `attributes` in `~/.config/git`), and ft's
  settings file. `~/.git-credentials` and `~/.config/git/credentials` are not among them.
- **Processes**: what runs in the same sandbox. Every program ends with the server, also a job of `ft_job` and a program
  that has put itself in the background.

Everything else is refused with "Permission denied" or "Operation not permitted".

## What it protects from

- Reading the rest of your home folder: SSH and cloud keys, browser profiles, other projects.
- Changing, emptying, moving or deleting files outside the project. This includes `/tmp`.
- Sending data away, or reaching a service on your own machine. Without `--network` no program gets a socket except
  a connected pair, which joins two programs inside.
- Unix sockets, also with `--network`. A program that can speak to Docker or to your service manager can have any
  program started outside. A pair of datagram sockets is refused too, because its ends can send to other sockets.
- Your other processes: a program inside cannot read their environment, memory or open files, trace them, change their
  limits or priority, or signal them. Holding back signals takes Linux 6.12. On an older kernel the server says when it starts that
  it cannot.
- More rights: `sudo`, `su` and other set-uid programs gain nothing inside.
- Ways around all this: files and sockets the server was started with are closed, except its stdin, stdout and stderr.
  io_uring, the kernel's key store, System V shared memory, semaphores and queues, POSIX queues, and typing into your
  terminal are refused. A 32-bit program is ended, because the filter does not know its calls.

## What it does not protect from

- **The project itself.** A program can delete all of it, also what git has not stored. It can write files that you or
  your tools run later, outside the sandbox: a Makefile, a test, the hooks and the configuration in `.git`, the scripts
  in `package.json`, `.claude/settings.json`. Look at a change before you run it.
- **The mode, owner and times of your other files.** Landlock does not cover them. A program cannot read or write a file
  outside, but it can make one unreadable, or readable for other users of the machine, when it knows its path. It can
  also see whether a path exists, its size and its times. A folder whose path it knows it can watch, and so learn the
  names of the files used in it and when they are opened or written.
- **Which processors your other programs run on.** A program can change that for them, as those that place their own
  threads need the same call.
- **Names of processes.** The command lines of all processes can be read, so a password given on one is visible.
- **The environment.** Programs get the variables `ft-mcp` was started with, or can read them from it. Do not start it
  with keys that a test must not see.
- **What the model sees.** The output of the tools goes to the model, and so to the company that runs it.
- **Load.** Nothing limits processor time, memory, processes or disk space.
- **The network, once you allow it.** With `--network` a program can send away all that it can read, and can reach every
  service on your machine that listens on an IP port.
- **Errors in the kernel.** The sandbox shares your kernel. For code that you believe to be hostile use a virtual
  machine.

It has not been tried as root. Root can change more of the system by ways that neither Landlock nor the filter covers.

## Programs that need more

| What fails | What to do |
|---|---|
| A toolchain in your home folder, such as `~/.rustup`, `~/.nvm` or `~/go` | `--read` with its folder, or `--write` when it stores packages there |
| Installing packages from the network | Install them before, or `--network` |
| Python's `multiprocessing`, and others that use shared memory by name | `--write /dev/shm`. Your other programs use that folder too |
| Tests that open a port, or use a database or a Unix socket | `--network` for a port. There is no option for Unix sockets |
| git in a worktree or a submodule, whose data is in another folder | `--write` with the `.git` folder of the main repository |
| git, when `~/.gitconfig` includes another file | `--read` with that file |
| A program that opens a terminal | It does not work inside |

Caches move below the temporary folder, by way of `XDG_CACHE_HOME` and `npm_config_cache`, so they are empty when a
server starts. To keep yours, use `--write ~/.cache` or `--write ~/.npm`.

## The ft tools inside

Most tools work as they do outside, within the folders above. These differ:

| Tool | Inside |
|---|---|
| `ft_http`, `ft_dns`, `ft_tls`, `ft_reach` | Served only with `--network` |
| `ft_rs` | Not served |
| `ft_kill` | Ends programs of the sandbox, and says "permission denied" for others |
| `ft_ps`, `ft_mem`, `ft_service`, `ft_port` | List processes and ports of the whole machine. The program behind a port is shown only for those inside |
| `ft_env`, `ft_limits` | `ft_env` reads only the processes inside |
| `ft_job` | Its programs end with the server |
| `ft_snapshot`, `ft_tail`, `ft_tmp` | What they store is in the temporary folder, and goes with it. `--write ~/.local/state` keeps snapshots |

The model is told in the server's instructions which folders it can write, the temporary one by its path, which ones
`--read` adds, that besides these only system folders and those on `PATH` can be read, and whether there is a network.

## What it needs

Linux 6.2 or newer on x86_64 or arm64, with Landlock turned on, as most distributions have it. Without that, and on
macOS, the server does not start and says what is missing; it never runs with less than you asked for. The sandbox has
been run on x86_64 only. A container can have it too, when its own rules allow the calls for Landlock.

If the server is killed with SIGKILL, only the programs that its tools started directly end with it. What those had
started, such as the processes of a running test, goes on, and so do programs in the background. They stay in the
sandbox. The temporary folder stays as well, and the next server with a sandbox removes it.
