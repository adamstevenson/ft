# leanft

Claude Code comes with file tools of its own: Read, Edit, Write, Grep, Glob and Bash. When `ft-mcp` is registered as
well, a session has both, and the model chooses. `leanft` changes Claude Code's settings so that file work goes through
ft, and so that your project's tests run while the model works. It is a switch and no service: it writes settings, and
nothing of it runs except two short hooks.

There are two ways to use it:

- **The whole session.** `leanft on` has every new session work through ft.
- **A helper.** `leanft on helper` leaves the session as it is. Claude can then hand coding work to an agent named
  `lean-ft`, which works through ft. See [The helper](#the-helper).

Register the server first, or a session has no file tools at all with `deny` on. `leanft` prints a note when the server
is missing:

```sh
claude mcp add --scope user ftmcp -- ~/.local/bin/ft-mcp
```

`ft-mcp` is no background service. Claude Code starts the program for each session, talks to it over its stdin and
stdout, and ends it with the session. The helper uses the server of the session it works for.

## A session with and without it

| | Without leanft | With `leanft on` |
|---|---|---|
| Instructions | Claude Code's own system prompt | Two short paragraphs about working through ft |
| File work | Built-in tools or ft, as the model likes | ft only |
| Shell | Bash | None; `ft_exec` runs programs from a list, `ft_test` any test command |
| Before an ft tool runs | Claude Code asks you, until you allow it | Nothing |
| After an edit | Nothing | Your tests run, and the model sees the result |
| At the end of a turn | Nothing | Your tests run, and the turn goes on while they fail |

Your `CLAUDE.md`, the other MCP servers and the built-in tools that are not about files stay as they are, unless you
use `--ft-only`.

## The pieces

| Piece | What it writes |
|---|---|
| `agent` | The file `~/.claude/agents/lean-ft.md`, and `"agent": "lean-ft"` in `settings.json` |
| `check` | A PostToolUse hook for `ft_batch`, `ft_write` and `ft_replace` |
| `gate` | A Stop hook |
| `allow` | `mcp__ftmcp` in `permissions.allow` |
| `deny` | Bash, Read, Grep, Glob, Edit, Write and NotebookEdit in `permissions.deny` |
| `helper` | The file `~/.claude/agents/lean-ft.md`, with the check and the gate in it, and nothing in `settings.json` |

What each costs you:

- **agent** replaces Claude Code's own system prompt, with everything it says about how to work and to answer.
- **check** and **gate** take the time your tests take. They run with your rights, unless the tests are a PHP file
  or you ask for `--sandbox`.
- **allow** means that nobody asks you before ft deletes a file, ends a process or runs a program. Turn off the tools
  you do not want for this: `ft tools off run ft_rm ft_kill`.
- **deny** takes away the shell, and Read, which also shows the model pictures and PDF files. The model can no longer
  `git push`, `pull`, `merge` or `rebase`; `ft_git` reads, adds, restores and commits.
- **helper** starts without your conversation, so it reads the files it needs once more. What it uses adds to the cost
  of the session.

## On and off

```console
$ leanft on
leanft (global): on: agent, check, gate, allow, deny
  agent: /home/you/.claude/agents/lean-ft.md, the model of the session, every tool of the session
  check: tests.php in a project that has one, in a sandbox, 12 seconds at most
  gate: tests.php in a project that has one, in a sandbox, 12 seconds at most
  allow: mcp__ftmcp in permissions.allow
  deny: Bash, Read, Grep, Glob, Edit, Write, NotebookEdit in permissions.deny
  settings: /home/you/.claude/settings.json. Sessions that start from now on have the change.
$ leanft off deny
leanft (global): off: deny
  settings: /home/you/.claude/settings.json. Sessions that start from now on have the change.
  the settings as they were: /home/you/.claude/settings.json.bak-leanft-...
  note: agent without deny: the prompt asks for ft, but the built-in file tools and Bash still work
  note: check without deny: an edit by a built-in tool or by Bash is not followed by the check
$ leanft status
leanft (global), /home/you/.claude/settings.json:
  [x] agent  a session runs as the agent lean-ft, whose short prompt has it work through ft
             /home/you/.claude/agents/lean-ft.md, the model of the session, every tool of the session
  [x] check  runs the project's tests after each edit by ft_batch, ft_write or ft_replace
             tests.php in a project that has one, in a sandbox, 12 seconds at most
  [x] gate   runs them when a turn ends, and holds it while they fail, at most 3 times in a row
             tests.php in a project that has one, in a sandbox, 12 seconds at most
  [x] allow  no permission prompt before a call of an ft tool
             mcp__ftmcp in permissions.allow
  [ ] deny   the built-in file tools and Bash are denied, so that file work goes through ft
  [ ] helper Claude can hand coding work to the agent lean-ft, and the session stays as it is
  [x] the MCP server ftmcp is registered (stdio)
...
$ leanft off
leanft (global): off: agent, check, gate, allow
  removed: /home/you/.claude/agents/lean-ft.md
...
```

`leanft on` and `leanft off` take the names of pieces. Without a name `off` means all of them, and `on` all but
`helper`, as it alone does not change the session. `leanft install` and `leanft uninstall` are other names for the two.
`leanft status <piece>...` exits 0 when those pieces are on; without a name it exits 0 when any is on.

Each call says what it changed, and a note names a combination that makes little sense. Open sessions keep what they
started with, so start a new one.

## The helper

```console
$ leanft on helper allow --check "npm test"
leanft (global): on: allow, helper
  allow: mcp__ftmcp in permissions.allow
  helper: /home/you/.claude/agents/lean-ft.md, the model of the session, no built-in file tools; its check: npm test, with your rights, 120 seconds at most
...
$ leanft off
leanft (global): off: allow, helper
...
```

Claude Code calls such a helper a subagent. Claude starts it with its Agent tool, gives it a task, and gets its answer
back. The helper has a conversation of its own, so what it reads and tries out does not fill yours.

**When Claude uses it.** Claude decides by the description in the agent's file. That says: for a coding task that is
clear and can be done without the session, above all for edits over several files in a project with tests. It says not
to use it for a question, or for a change of a few lines. You can also ask for it, as in "use the lean-ft agent for
this", or with `@agent-lean-ft`.

**What it can use.** The ft tools and the other tools a subagent gets, without Bash, Read, Grep, Glob, Edit, Write and
NotebookEdit. Your session keeps all of them. A tool named with `--tools` is not taken from the helper. It runs on the
model of the session, unless you give `--model`, or Claude or `CLAUDE_CODE_SUBAGENT_MODEL` names another.

**Permissions.** They are those of the session. Without `allow` Claude Code asks you before each call of an ft tool.

**Your tests.** They run after each edit the helper makes with `ft_batch`, `ft_write` or `ft_replace`, and once more
when it wants to answer. While they fail it is sent back to work, at most three times in a row. After that it answers
all the same, so read what it says about the tests.

You do not need `check` and `gate` for this, since the helper's file has both hooks in it. These are the reasons:

- Claude Code runs the hooks of `settings.json` after a subagent's calls too. So with `check` on, an edit by any
  subagent through ft is followed by your tests.
- A `Stop` hook in `settings.json`, which is what `gate` writes, does not run at the end of a subagent. That is the
  event `SubagentStop`. Claude Code makes a `Stop` hook in an agent's file into one of that event.
- With `check` and `helper` both on, the tests still run once after an edit, because Claude Code runs the same command
  only once.
- With `gate` and `helper` both on, each has its own count of holds, and your session is not held while a helper is
  still at work.

**Together with `agent`.** Both pieces share one file. A session that runs as `lean-ft` then has the tests and lacks the
built-in file tools even when `check`, `gate` or `deny` is off, and `leanft` prints a note about it. Turning one of the
two off keeps the file for the other.

The tools, the tests and the holds were tried with Claude Code 2.1.358 in its mode `-p`, with a program in the place of
the model. How often a real model hands work over was not measured. What stands here of permission prompts,
`@agent-lean-ft` and trusted folders is from Claude Code's documentation. That also says that an open session notices a
new agent file within seconds.

## Options of leanft on

| Option | What it does |
|---|---|
| `--check <file or command>` | The project's tests |
| `--sandbox` | The tests run in a sandbox, whatever their language |
| `--no-sandbox` | Back from `--sandbox` |
| `--tools "mcp__github,..."` | Other tools for the agent and for `allow`. A built-in tool named here, such as Bash, is allowed and not denied |
| `--model <id>` | The model of the agent. Without it that of the session |
| `--ft-only` | The agent has ToolSearch, the ft tools and those of `--tools`, and no others |
| `--all-tools` | Back from `--ft-only` |
| `--project <folder>` | Changes the settings of one project, `<folder>/.claude`. Also for `off` and `status` |
| `--dry-run` | Shows the files as they would be, and writes nothing. Also for `off` |

`leanft` remembers all but the last two for later calls, in `~/.claude/leanft.json`. An empty value, as in `--model ""`,
takes one back. It forgets them when no piece is on.

With `--ft-only`, `deny` is not needed and stays off. The list of tools is made at that moment, so run `leanft on
agent` again after you turned ft tools on or off.

## Your tests

`--check` says how to run them:

- A PHP file, such as `tests.php`, runs in a sandbox: it sees only the project's folder, and cannot start programs or
  use the network. It has 12 seconds. This needs `php`.
- Any other file of the project has to be executable.
- Everything else is a command line, such as `"npm test"` or `"make check"`.

The last two run with your rights, for at most 120 seconds; see [Tests in a sandbox](#tests-in-a-sandbox). Without
`--project` the command runs in every project you open, so it is best given together with `--project`:

```sh
leanft on check gate --project ~/shop --check "npm test"
```

After an edit the model sees the exit code, and of a failure the lines that tell of it and the last ten. The check
speaks only for the folder the session works in: after an edit elsewhere the model reads `check: skipped`. This is the
line it gets after an edit that broke nothing:

```console
$ echo '{"session_id": "s1", "cwd": "/work/shop", "tool_name": "mcp__ftmcp__ft_write", "tool_input": {"file": "/work/shop/src/cart.py", "content": "x"}}' | leanft hook autoCheck true
{"hookSpecificOutput":{"hookEventName":"PostToolUse","additionalContext":"check: true: exit 0 (...s)"}}
```

`check` watches `ft_batch`, `ft_write` and `ft_replace`. A change by another tool, such as `ft_mv`, is noticed
by `gate` when the turn ends.

## Tests in a sandbox

The model writes your project's files, and the tests run them, so what the model writes runs with your rights. With
`leanft on check gate --sandbox` or `leanft on helper --sandbox` every check runs in a sandbox of the Linux kernel,
whatever its language. `--no-sandbox` takes that back.

The tests can then:

- write to the project and to a temporary folder of their own, which goes when they end;
- read the project, the programs and libraries of the system, the folders on your `PATH`, and the settings of git and
  of ft, but not the rest of your home folder;
- open no network connection, not even to this machine.

Programs they leave running are ended with them. Tests that need a database, a server on a port, or a cache in your
home folder such as `~/.cargo` fail in it, as they do without a network. There is no option to open it further.

The sandbox needs Linux 6.2 or newer with Landlock turned on. Without that `leanft on --sandbox` refuses and says why,
and a hook that finds none does not run the check, and tells the model so. The same goes for a session in your home
folder itself, as the sandbox is for one project. A PHP file keeps the limits it has without `--sandbox`.

What this does not protect: everything the model does with its tools. `ft_run`, `ft_exec` and the edits themselves
run outside this sandbox, and a program written into the project runs with your rights when you start it yourself.
Register the server as `ft-mcp --sandbox` to hold its tools to the project too.

## For one project

`leanft on --project <folder>` leaves every other project as it is. Claude Code follows the entries of a project's
`permissions.allow` only once you have trusted its folder in a session. The same holds for the tests of a helper that a
project has.

**Do not commit what it writes.** The hooks in `<folder>/.claude/settings.json` name `leanft` by its whole path on your
machine, so for anybody else who works on the project they fail. Keep that file out of the repository, or turn leanft
on for all your projects instead.

## What stays and what goes

`leanft` changes only its own entries. It copies `settings.json` to `settings.json.bak-leanft-<time>` before each
change, and records in `leanft.json` what it added. `leanft off` takes out exactly that. A permission that was there
before stays, and so does the agent you had set before. When you changed `agents/lean-ft.md`, it keeps a copy as
`lean-ft.md.bak-leanft-<time>` before it replaces or removes the file. It changes nothing while it cannot read
`leanft.json` or the agent's file.

The hooks name `leanft` by its whole path. If you move the program, run `leanft on` again. A command of yours that runs
a hook of `leanft` and does other work too, or gives the hook to another program to run, stays as it is, so correct the
path or the check there by hand. An entry of `leanft` beside it is renewed all the same.
