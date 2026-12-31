# ft

ft is a set of tools with which a language model edits, searches and inspects files, looks at the machine and the
network, and runs programs. There are 58 of them. Claude Code and other MCP clients get them from the server `ft-mcp`.
People, scripts and models that have only a shell use the command line `ft`.

A model with only a shell and a simple edit tool spends much of its work on quoting, on reading files again to see
whether an edit went in, and on long output. With ft it sends plain arguments. An edit names the exact text to change.
A file gets all of its edits or none, and ft refuses an edit whose text is not there, or whose result would not parse.
An answer starts with the conclusion.

**It costs less, takes less time and makes fewer mistakes than the built-in tools.** Claude Code did the same 41 tasks
with its built-in tools and with ft, in 1,272 pairs of sessions with eight models:

| | Built-in tools | ft | Difference |
|---|---|---|---|
| Right at the first try | 92.8% | 97.4% | |
| Right in the end, after at most two corrections | 98.1% | 99.9% | 1 miss instead of 24 |
| Cost of one right answer | $0.801 | $0.453 | 43% less |
| Time to one right answer | 145 s | 91 s | 38% less |
| Tool calls in a session | 25.2 | 9.1 | 64% fewer |

The gain is largest when files are edited: 57% less cost and 49% less time. A few tasks on which the built-in tools do
very badly raise the averages; in the middle pair ft cost 17% less and took 19% less time. The author of ft wrote the
tasks and used many of them to improve ft, so your own work will differ. [docs/BENCHMARKS.md](docs/BENCHMARKS.md) has
the numbers for each model, how they were measured, and the tasks on which ft does not win.

**An edit.** Two files change in one call. This is what a model sends, and what it gets back:

```mcp
ft_batch {"base": "/work/shop",
  "src/cart.py": [
    {"op": "replace", "anchor": "def total(prices):", "with": "def grossTotal(prices):"},
    {"op": "replace", "anchor": "return total(prices)", "with": "return grossTotal(prices)"}],
  "src/invoice.py": [
    {"op": "replace", "anchor": "import total", "with": "import grossTotal"},
    {"op": "replace", "anchor": "{total(prices):.2f}", "with": "{grossTotal(prices):.2f}"}]}

{"status":"success","written":[{"file":"/work/shop/src/cart.py","edits":2,"changed":true,"note":"file state is current in your context — no need to Read it back"},{"file":"/work/shop/src/invoice.py","edits":2,"changed":true,"note":"file state is current in your context — no need to Read it back"}],"failed":[]}
```

The next edit would break the file, so nothing is written:

```mcp
ft_batch {"base": "/work/shop", "src/cart.py": [{"op": "replace", "anchor": "sum(prices)", "with": "sum(prices"}]}

{"status":"failure","written":[],"failed":[{"file":"/work/shop/src/cart.py","reason":"refusing to write — the result would not parse: invalid Python: SyntaxError: '(' was never closed (line 5)\n  nothing was written; pass allow_invalid=true to write it anyway"}]}
```

**A search.** What stands after the file and the line number is the line itself, ready to be the `anchor` of an edit:

```mcp
ft_grep {"base": "/work/shop", "files": ["src"], "recursive": true, "pattern": "TAX_RATE|grossTotal"}

6 matching lines in 2 of 2 files (src/cart.py 4, src/invoice.py 2)
src/cart.py:1:TAX_RATE = 0.19
src/cart.py:4:def grossTotal(prices):
src/cart.py:5:    return sum(prices) * (1 + TAX_RATE)
src/cart.py:9:    return grossTotal(prices) * (1 - percent / 100)
src/invoice.py:1:from cart import grossTotal
src/invoice.py:5:    return f"{customer} owes {grossTotal(prices):.2f}"
```

**Several questions in one call.** `ft_pipe` runs other ft tools, one after another or each on the output of the one
before:

```mcp
ft_pipe {"base": "/work/shop", "steps": [
  {"tool": "tally", "files": ["access.log"], "field": "path", "where": "status>=500"},
  {"tool": "grep", "files": ["src"], "recursive": true, "pattern": "TAX_RATE", "files_only": true},
  {"tool": "outline", "pipe": "files"}]}

2 segments: 2 answered
# tally access.log
3 values of path from 3 of 5 access-log lines (where status>=500), 1 distinct
      3  /pay
----
# grep TAX_RATE | outline — 1 file in
steps[1] (grep): 1 of 2 files match, 2 matching lines
1 file, one call each
src/cart.py: 2 declarations in 9 lines
    4: def grossTotal(prices):  (lines 4-5)
    8: def discount(prices, percent):  (lines 8-9)
```

The examples use the small project in `tests/fixtures/shop`.

## Pick what you need

| Part | What it does | Who it is for | Does it change Claude Code's settings? | On | Off |
|---|---|---|---|---|---|
| `ft` | The command line | People, scripts, models with a shell | No | `./install.sh --parts ft` | `./uninstall.sh --parts ft` |
| `ft-mcp` | Offers the ft tools to a model, over MCP | Users of Claude Code or another MCP client | Only the list of MCP servers | `claude mcp add --scope user ftmcp -- ~/.local/bin/ft-mcp` | `claude mcp remove --scope user ftmcp` |
| `leanft` | Makes Claude Code do its file work through ft, and runs your tests as it edits | Users of Claude Code who want ft in place of the built-in tools | Yes, `~/.claude/settings.json` and one agent file | `leanft on`, or `leanft on helper` for an agent beside the session | `leanft off` |
| `ft-hook` | Hooks that point a session to ft or hold code for a review | Users of Claude Code who keep the built-in tools, or want reviews | Yes, `~/.claude/settings.json` | `ft-hook on` | `ft-hook off` |
| `codeloop` | Has Claude Code work on one task in a sandbox, until the project's tests pass | People and scripts with a task that tests can judge | No | `codeloop "<task>"` | It ends by itself |

`ft` and `ft-mcp` work alone. `leanft` and `ft-hook` need `ft-mcp` registered under the name `ftmcp`. `codeloop` needs
`ft-mcp` installed, but not registered. Single tools and groups of tools are switched off in a settings file: see [Turn
tools on and off](#turn-tools-on-and-off).

## Install

ft is built from source and needs Linux, a C++20 compiler, GNU make, pkg-config and nine libraries. This installs them:

| System | Command |
|---|---|
| Debian, Ubuntu | `sudo apt-get install g++ make pkg-config libpcre2-dev libssl-dev zlib1g-dev liblzma-dev libbz2-dev libzstd-dev libbrotli-dev libcurl4-openssl-dev libzip-dev` |
| Fedora | `sudo dnf install gcc-c++ make pkgconf-pkg-config pcre2-devel openssl-devel zlib-devel xz-devel bzip2-devel libzstd-devel brotli-devel libcurl-devel libzip-devel` |
| openSUSE | `sudo zypper install gcc-c++ make pkgconf-pkg-config pcre2-devel libopenssl-devel zlib-devel xz-devel libbz2-devel libzstd-devel libbrotli-devel libcurl-devel libzip-devel` |
| Arch | `sudo pacman -S --needed gcc make pkgconf pcre2 openssl zlib xz bzip2 zstd brotli curl libzip` |
| Alpine | `sudo apk add g++ make pkgconf pcre2-dev openssl-dev zlib-dev xz-dev bzip2-dev zstd-dev brotli-dev curl-dev libzip-dev` |

ft has been built and tested on Debian 13, with g++ 14, g++ 13 and clang 19. The other systems are untried, and so is
macOS, for which `install.sh` knows the Homebrew packages.

Then get the source, build it and install it:

```sh
git clone https://github.com/adamstevenson/ft.git
cd ft
./install.sh --register
```

`install.sh` names what is missing, if anything. Then it builds, which takes a few minutes, copies the programs to
`~/.local/bin`, and registers `ft-mcp` with Claude Code for all your projects. Without `--register` it changes nothing
of Claude Code and prints the command that does it. `~/.local/bin` has to be on your `PATH`. Most of the libraries go
into the programs, so run it again when your system has updated one of them, such as OpenSSL.

Check that it works:

```sh
ft --version                 # ft 1.0.1
ft-mcp </dev/null            # prints nothing when the server can start, else the reason
claude mcp get ftmcp         # Status: ✔ Connected
```

The last one tells the status only in a folder you have trusted in a session of Claude Code; the first two work
anywhere. Inside a session, `/mcp` lists the server.

To install only some parts, name them: `ft`, `mcp`, `hook`, `leanft`, `codeloop`. `--prefix` chooses another
place.

```sh
./install.sh --parts ft
./install.sh --parts "mcp leanft" --prefix ~/apps
```

`make -j"$(nproc)"` followed by `make install PREFIX=... PARTS="..."` does the same without the check of what is needed.

## Use it from the command line

`ft help` lists the commands, and `ft help <command>` or `ft <command> --help` explains one. All options stand before
the first other argument. These examples go on with the project after the edit at the top of this page:

```console
$ ft grep -r 'def ' src
3 matching lines in 2 of 2 files (src/cart.py 2, src/invoice.py 1)
src/cart.py:4:def grossTotal(prices):
src/cart.py:8:def discount(prices, percent):
src/invoice.py:4:def invoice(customer, prices):
$ ft show src/cart.py 4 5
src/cart.py: lines 4-5 of 9, spaces
4:def grossTotal(prices):
5:    return sum(prices) * (1 + TAX_RATE)
$ ft replace TAX_RATE VAT_RATE src/cart.py
ft: 2 replacement(s) in 1 file(s); done, no need to check
src/cart.py: 2 replacement(s)
$ ft tally --field ip access.log
5 values of ip from 5 access-log lines, 3 distinct
      3  203.0.113.7
      1  198.51.100.2
      1  198.51.100.9
```

The exit code is 0 for success, 1 for an error and 2 when nothing matched. `ft help batch` shows how to give several
edits at once.

## Use it from Claude Code

`ft-mcp` is no background service. Claude Code starts the program for each session and talks to it over its stdin and
stdout. It ends with the session, so there is nothing to start, stop or watch over.

Once it is registered, start a new session and work as before. The tools have names such as `mcp__ftmcp__ft_batch`.
The model finds them by itself, next to the built-in ones, and Claude Code asks for your permission before it calls one.

- To stop the questions, run `leanft on allow`.
- To have the model use ft and not the built-in file tools, run `leanft on`; the section on [leanft](#leanft) says what
  that changes.
- To keep your session as it is and have Claude hand coding work to an agent that uses ft, run `leanft on helper allow`.

## Use it from another MCP client

`ft-mcp` speaks MCP over stdin and stdout, needs no arguments and opens no port. Most clients take this form, with the
whole path:

```json
{
  "mcpServers": {
    "ftmcp": {
      "command": "/home/you/.local/bin/ft-mcp",
      "args": []
    }
  }
}
```

Relative paths in a call start from the folder the client starts the server in, unless the call gives `base`.

## For language models

If you were asked to **set these tools up**, run `./install.sh --register`, then the checks above, and tell the user to
start a new session. Ask before you run `leanft on` or `ft-hook on`, since both change how every later session behaves.

If you were asked to **use them**:

1. Edit with one `ft_batch` call for the whole change, all files in it. Copy each `anchor` exactly, with its spaces and
   tabs. It has to occur once in the file; for one that repeats, add `hint` with its line number.
2. Take anchors from what you already have: the task, a line `ft_grep` printed, an earlier `ft_show`. Do not read a
   file only to check an anchor, because `ft_batch` checks it.
3. Trust the answer. A file listed under `written` is as you asked. For a file under `failed` nothing was written: read
   the reason and send that file again with all its edits.
4. Put independent questions into one `ft_pipe` call. A step can use any ft tool except `ft_batch`, `ft_write`,
   `ft_replace`, `ft_rm`, `ft_rs` and `ft_pipe` itself.
5. Ask for the answer and not for the data. `ft_tally` counts, `ft_stats` adds up, `ft_json` and `ft_table` take one
   part of a document, and `filter` keeps only the matching lines of an answer. The tools whose answer is only
   what they changed, such as `ft_batch` and `ft_mv`, take no `filter`.
6. Give paths as absolute, or give `base` once. Tools that read files also take folders and globs such as `src/*.py`;
   `ft_batch`, `ft_replace` and `ft_rm` take each file by its name.

In Claude Code a tool may have to be loaded with ToolSearch before you call it directly. A step of `ft_pipe` needs no
loading.

**When a tool is missing,** the user may have turned it off. `ft tools` on the command line shows that. Do the work
with the tools you have, or tell the user which tool you need. Do not turn it on yourself.

**Never do these:**

- Do not write files with `sed -i`, a here-doc or a script when `ft_batch` and `ft_write` are there.
- Do not pass `allow_invalid` or `force` to get past a refusal, unless the user wants that result.
- Do not send a refused call again unchanged.
- Do not change the settings of ft, `leanft` or `ft-hook` unless the user asked for it.

### The tools

On the command line the same names work without `ft_`, for example `ft grep`. Eight tools exist only in the server:
`ft_pipe`, `ft_run`, `ft_exec`, `ft_git`, `ft_each`, `ft_retry`, `ft_job` and `ft_rs`.

| Group `read` | |
|---|---|
| `ft_show` | Read files, or a range, a block or a span of them |
| `ft_grep` | Search files with regular expressions |
| `ft_ls` | List folders, with sizes and times |
| `ft_find` | Find files by name, size, age or type |
| `ft_outline` | List the declarations of a file |
| `ft_index` | List the declarations in a folder |
| `ft_def` | Read one function or class by its name |
| `ft_stat` | Describe a path: kind, size, owner, mode, encoding |
| `ft_du` | Show what takes the space in a folder |
| `ft_hash` | Compute checksums, and find duplicate files |
| `ft_diff` | Compare files, folders or a version in git |
| `ft_stats` | Count, add up and average numbers |
| `ft_tally` | Count how often each value occurs |
| `ft_table` | Summarize and filter CSV, TSV and JSON Lines files |
| `ft_json` | Show the shape of a JSON file, or one part of it |
| `ft_tail` | Show the lines added to a log since the last call |
| `ft_secrets` | Find keys, tokens and passwords, and show them masked |
| `ft_git_status` | Summarize the state of a git repository |
| `ft_pipe` | Run several tools in one call |

| Group `edit` | |
|---|---|
| `ft_batch` | Make all edits of a change, in one or more files |
| `ft_write` | Create a file, or replace one whole |
| `ft_replace` | Replace a text or a pattern across files |
| `ft_encoding` | Report charset and line endings, and convert them |

| Group `files` | |
|---|---|
| `ft_rm` | Delete files and empty folders |
| `ft_mkdir` | Create folders |
| `ft_mv` | Move and rename, without overwriting |
| `ft_cp` | Copy, without overwriting |
| `ft_chmod` | Change modes |
| `ft_link` | Create symlinks, and find broken ones |
| `ft_tmp` | Create scratch files and folders |
| `ft_snapshot` | Save files, compare with the copy, and restore them |
| `ft_archive` | Create, list, read, compare and extract archives |
| `ft_decode` | Decode or encode base64, hex, JWT, certificates and more |

| Group `system` | |
|---|---|
| `ft_ps` | List processes, and who holds a file open |
| `ft_port` | Show who listens on a port |
| `ft_df` | Show free disk space |
| `ft_limits` | Show the limits of a process beside its use |
| `ft_env` | Show the environment of a process, with secrets masked |
| `ft_mem` | Show memory, and the processes that hold it |
| `ft_service` | Show the health of a daemon |
| `ft_cron` | List scheduled jobs and their next runs |
| `ft_sys` | Describe the machine |
| `ft_whoami` | Describe the user, the groups and the programs on the path |
| `ft_time` | Convert times, and compute spans |
| `ft_wait` | Wait for a file, port, process, log line or URL |
| `ft_kill` | End processes |

| Group `network` | |
|---|---|
| `ft_http` | Make HTTP requests |
| `ft_dns` | Look up DNS records |
| `ft_tls` | Inspect the TLS certificate of a server |
| `ft_reach` | Test whether a host and port can be reached |

| Group `run` | |
|---|---|
| `ft_run` | Run a PHP file or PHP code |
| `ft_exec` | Run one program from a list, without a shell |
| `ft_test` | Run a test suite, and show only the failures |
| `ft_git` | Run a git command that reads, adds, restores or commits |
| `ft_each` | Run one step for each of many items |
| `ft_retry` | Run a step again until it works |
| `ft_job` | Run programs in the background |
| `ft_rs` | Hand a command to a relay program of yours; off until you name one |

## Turn tools on and off

`ft tools` changes which tools a model is offered. It takes names of tools and of the six groups above:

```console
$ ft tools off network ft_kill
/home/you/.config/ft/config.json is written: 52 of the 58 tools are on.
A session that is already open keeps the tools it started with until its MCP server is started again; in Claude Code, /mcp reconnects it.
$ ft tools on ft_http
/home/you/.config/ft/config.json is written: 53 of the 58 tools are on.
...
$ ft tools reset
/home/you/.config/ft/config.json is written: 57 of the 58 tools are on.
...
```

The one that stays off is `ft_rs`, until you name a relay program.

`ft tools` without more lists every tool as on or off. A tool that is off is not in the list the model gets, cannot be
called, and is not mentioned in the texts of the others. A session that is already open keeps its tools until you
reconnect the server: run `/mcp` in Claude Code, or start a new session. The command line `ft` always has every command.

Fewer tools also mean less for the model to read. The descriptions of all tools are 47 kB of JSON, those of the group
`read` 16 kB, and those of `read` and `edit` together 21 kB. Claude Code gives the model 12 kB of the 47 at the start
and the others when it needs them; another client may give it all of them at once.

The settings are in `~/.config/ft/config.json`, which you can also write by hand. All keys are optional:

```json
{
    "tools": {
        "only": ["read", "edit", "run"],
        "off": ["ft_job"]
    },
    "exec": { "programs": ["cargo", "go"] },
    "zone": "Europe/London"
}
```

- `only` leaves out every tool that it does not name. Without it all tools are on. `off` wins over `only`.
- `exec.programs` adds programs that `ft_exec` and `ft_job` may run.
- `zone` is the time zone that `ft_time` and `ft_cron` show beside UTC.

The name `run` means the group, and `ft_run` the tool. A name that does not exist is an error, and `ft-mcp` does not
start with it. The groups choose what a model is offered and are not a sandbox: a program that `ft_exec` runs can do
whatever you can.

**Another set for one project.** Give the project a settings file of its own, and register the server there with
`FT_CONFIG`:

```sh
cd /work/shop
FT_CONFIG=/work/shop/ft.json ft tools off run network
claude mcp add --scope local ftmcp -e FT_CONFIG=/work/shop/ft.json -- ~/.local/bin/ft-mcp
```

In that folder Claude Code uses this registration in place of the one for all projects.
[docs/CONFIG.md](docs/CONFIG.md) describes every key.

## leanft

Claude Code has file tools of its own, and with ft registered a model chooses between the two. `leanft` settles that in
favor of ft. It is a switch: it writes entries into Claude Code's settings and takes them out again. There are two ways
to use it:

| | The whole session | A helper that Claude calls |
|---|---|---|
| Turn it on | `leanft on` | `leanft on helper allow` |
| Who works through ft | The session itself | The agent `lean-ft`, to which Claude hands coding work with its Agent tool |
| Your session | Has a short prompt of its own, and no built-in file tools | Stays as it is |
| Your tests run | After each edit, and before a turn ends | After each edit of the helper, and before it answers |

With the helper, Claude decides when to hand work over, for example an edit over several files in a project with tests.
You can also say so: "use the lean-ft agent for this".

`leanft` has six pieces, and each can be on without the others. `leanft on` alone means the first five:

| Piece | What it does | What it costs you |
|---|---|---|
| `agent` | A session runs as the agent `lean-ft` | Its short prompt replaces Claude Code's own system prompt |
| `check` | Your project's tests run after each edit with `ft_batch`, `ft_write` or `ft_replace` | The time the tests take |
| `gate` | A turn cannot end while the tests fail, at most three times in a row | The same, and longer turns |
| `allow` | Claude Code does not ask before it calls an ft tool | ft can delete files and run programs without asking you |
| `deny` | Bash, Read, Grep, Glob, Edit, Write and NotebookEdit are denied | No shell, and no viewing of images and PDF files with Read |
| `helper` | Claude can hand coding work to the agent `lean-ft` | A helper reads the files anew, and its work adds to the cost of the session |

Without leanft, a model edits with the built-in tools or with ft, whichever it picks, and runs tests when it thinks of
it. With all of leanft it reads, searches, edits and runs programs only through ft. After such an edit it sees a line
like `check: npm test: exit 0`, and it goes on working when it wanted to stop with failing tests.

```sh
leanft on                            # all pieces but helper
leanft on --check "npm test"         # the same, with the command that runs your tests
leanft on helper allow               # the helper, without a question before each call of an ft tool
leanft on allow                      # one piece
leanft off deny                      # one piece off: the built-in tools are back
leanft status                        # what is on
leanft off                           # everything off again
```

- `--dry-run` shows what would be written. `--project <folder>` changes the settings of one project in place of yours.
  They then name `leanft` by its whole path on your machine, so do not commit that project's `.claude/settings.json`.
- Without `--check` the tests are the file `tests.php`, in projects that have one. In other projects nothing runs.
- With `--sandbox` the tests run in a sandbox of Linux: they write to the project alone and have no network.
- Changes hold for sessions that you start later. Your other settings stay, and the file is copied before each change.

With `deny` on, programs run through `ft_exec`, which takes only those on its list and in `exec.programs`, and through
`ft_test`, which runs any test command it is given. `git push`, `pull`, `merge` and the like are left to you.
[docs/LEANFT.md](docs/LEANFT.md) has the options and exactly what is written.

## codeloop

`codeloop` gives Claude Code one task without a window, and goes on until the project's tests pass:

```sh
codeloop --check "npm test" "The discount in src/cart.js is applied twice. Fix it."
```

The model has only the ft tools. They and the tests run in a sandbox, which can write only in the project and has no
network. It stops at 2 dollars or after 4 turns; `--budget` and `--turns` change that. It exits 0 when the model has
finished and the tests pass, so a script or another model can call it. [docs/CODELOOP.md](docs/CODELOOP.md) has the
rest, and what the sandbox does not protect from.

## The sandbox

Registered as `ft-mcp --sandbox`, the server holds the ft tools and every program they start to one project: they can
write only there, cannot read the rest of your home folder, and have no network. It needs Linux 6.2 or newer.

```sh
claude mcp remove --scope user ftmcp # when it is registered without the sandbox
claude mcp add --scope user ftmcp -- ~/.local/bin/ft-mcp --sandbox
```

The sandbox covers the ft tools and not the other tools of a session, so it matters which of those are left:

| | Only ft tools | ft tools sandboxed |
|---|---|---|
| `codeloop` | Yes, and ToolSearch, which loads them | Yes |
| `leanft on` | No: the built-in file tools and Bash are off, the other tools stay | No |
| `leanft on --ft-only`, with `ft-mcp` registered with `--sandbox` | Yes, and ToolSearch, which loads them | Yes |

The sandbox has tests of its own, but no independent security review yet. [docs/SANDBOX.md](docs/SANDBOX.md) says what
it protects from and what it does not.

## The hooks

`ft-hook` has seven hooks. `ft-hook on` turns on the three that suit everybody:

- `ftGuard` refuses a Bash command that edits a file with `sed -i`, a here-doc or the like, and names the ft tool for
  it.
- `searchGuard` refuses a `ugrep` pattern that would take gigabytes of memory.
- `ftNudge` tells the model once a session how to do the same with fewer calls.

The other four check code. Turn them on by name, for example `ft-hook on reviewGate`. `reviewGate` and `cleanCodeGate`
ask a model for a review through `claude -p`, which costs money or quota each time. `cleanCodeLint`, `cleanCodeNudge`
and `cleanCodeGate` hold to one house style, which cannot be changed.

`ft-hook status` shows them, and `ft-hook off [hook...]` takes them out. `--project <folder>` works as it does for
`leanft`. [docs/HOOKS.md](docs/HOOKS.md) describes each.

## Uninstall

```sh
./uninstall.sh --dry-run             # shows what it would do
./uninstall.sh                       # everything
./uninstall.sh --parts "hook leanft" # only these parts
```

It turns `leanft` and the hooks off, takes out the registration of `ft-mcp`, and removes the programs. If you installed
with `--prefix`, give the same one. If you have deleted `leanft` or `ft-hook` by hand, it uses the ones in `build` to
clean Claude Code's settings, and without those it stops and tells you how to get them back. Settings that call the
programs of another installation stay, and it names them.

These stay behind, and `--purge` removes them: your settings in `~/.config/ft`, the state in `~/.local/state/ft`, and
the logs and state of the hooks in `~/.claude`.

These stay in any case:

- What you turned on with `--project`. Run `leanft off --project <folder>` and `ft-hook off --project <folder>` before
  you uninstall.
- A registration for one project, made with `claude mcp add --scope local`. Run `claude mcp remove --scope local ftmcp`
  in that project's folder.
- The copies of your Claude Code settings, `~/.claude/settings.json.bak-*`, and of an agent file that you had changed,
  `~/.claude/agents/lean-ft.md.bak-*`. Delete them when you no longer want them.
- Where there was none before, a `settings.json` with `{}` in it, and empty folders such as `~/.claude/agents`.
- What the hooks remember of a session, in small files in `$TMPDIR` or `/tmp`: `ftmcp-nudge-*.json`,
  `cleancode-nudge-*.json`, `leanft-checks-*.json` and `review-gate-*.json`. Most systems clear that folder themselves.

## Troubleshooting

- **The session has no ft tools.** Run `ft-mcp </dev/null`. It prints nothing when all is well, and otherwise the
  reason. The usual one is a mistake in `~/.config/ft/config.json`; correct it or delete the file. Then `claude mcp get
  ftmcp` shows whether the server is registered and with which path.
- **One tool is missing.** `ft tools` shows whether it is off and which file says so. After a change, reconnect with
  `/mcp`.
- **The model still uses the built-in tools.** Both are there, and it chooses. `leanft on agent allow deny` makes it
  use ft.
- **With leanft on, the model cannot run a program.** Add the program to `exec.programs` in the settings file, or bring
  Bash back with `leanft off deny`.
- **`ft: command not found`, or the build fails.** Put `~/.local/bin` on your `PATH`. For a failed build,
  `build/install.log` has the messages of the compiler.

## More

- [docs/CONFIG.md](docs/CONFIG.md): the settings file, and the environment variables
- [docs/LEANFT.md](docs/LEANFT.md): leanft in full
- [docs/CODELOOP.md](docs/CODELOOP.md): codeloop in full
- [docs/HOOKS.md](docs/HOOKS.md): each hook
- [docs/SERVER.md](docs/SERVER.md): how the MCP server behaves
- [docs/SANDBOX.md](docs/SANDBOX.md): `ft-mcp --sandbox`, which holds the tools and all they run to one project
- [docs/BEHAVIOR.md](docs/BEHAVIOR.md): the rules ft holds to
- [docs/DEVELOPING.md](docs/DEVELOPING.md): building, testing, speed and the source
- [docs/BENCHMARKS.md](docs/BENCHMARKS.md): the comparison with the built-in tools

ft is published under the [MIT License](LICENSE). It contains yyjson, which has an MIT License of its own in
`thirdParty/yyjson`.
