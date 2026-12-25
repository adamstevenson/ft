# codeloop

`codeloop` gives Claude Code one coding task, without a window, and holds it to the tests of the project. The model
works with the ft tools in a sandbox. When it says that it is done and the tests fail, it gets the failures and has to
go on. The run ends when the tests pass, when the money or the turns are used up, or when Claude Code cannot go on.

```sh
cd ~/shop
codeloop --check "npm test" "The discount in src/cart.js is applied twice. Fix it."
```

It needs Claude Code, as the program `claude` on your `PATH`, and `ft-mcp`, in the folder of `codeloop` or on the
`PATH`. `ft-mcp` need not be registered. The sandbox needs Linux 6.2 or newer with Landlock.

## What it does

1. It checks that the tests can be run and that `ft-mcp` starts with its sandbox. If not, it ends before a model has
   cost anything. Of a command line it only looks for the first program.
2. It starts `claude` once, with a short system prompt of its own and with `ft-mcp` for its only tools. The built-in
   tools, your other MCP servers, your settings, your plugins and your `CLAUDE.md` are left out. Only ToolSearch stays,
   with which the model loads an ft tool when it needs one.
3. After each edit by `ft_batch`, `ft_write` or `ft_replace` the tests run, and the model reads their result with the
   answer to the edit.
4. When the model ends its turn, the tests run again. If they fail, the next turn begins with what failed.
5. It stops what the run left running, removes its temporary files and says in one line how it ended.

If the project has a `CLAUDE.md` or an `AGENTS.md`, the prompt tells the model to read it first.

You see a line for each turn, the answer of the model, and what failed:

```text
codeloop: works in /home/you/shop; transcript: /home/you/.local/state/ft/codeloop/20260301-101500-k3VxQa.jsonl
turn 1 of 4: 6 tool calls, 1 edit, $0.11
I removed the second call of discount() in src/cart.js.
the tests fail: npm test: exit 1 (1.20s)
FAILED: a cart without a discount
turn 2 of 4: 3 tool calls, 1 edit, $0.05
An empty discount now counts as zero.
codeloop: done, and the tests pass; 2 turns, $0.16; transcript: /home/you/.local/state/ft/codeloop/20260301-101500-k3VxQa.jsonl
```

## How it differs from leanft

| | leanft | codeloop |
|---|---|---|
| What it is | A switch in Claude Code's settings | A program that runs one task and ends |
| Who works with the model | You, in a session | Nobody; the model cannot ask |
| Your settings | Changed until `leanft off` | Neither read nor changed |
| The tools | Run with your rights | Run in a sandbox of the project |
| The tests | After an edit, and once when a turn ends | After an edit, and at the end of every turn |
| Limits | None | A budget and a number of turns |

Use `leanft` when you want to talk with the model. Use `codeloop` for a task that tests can judge, and from scripts.

## Options

| Option | What it does | Without it |
|---|---|---|
| `--folder <folder>` | The project | The current folder |
| `--check <file or command>` | The project's tests: a file in the project, or a command line such as `"npm test"` | `tests.php`, in a project that has one |
| `--model <id>` | The model, as `claude --model` takes it | The one Claude Code takes by itself |
| `--effort <level>` | `low`, `medium`, `high`, `xhigh` or `max` | `low` |
| `--budget <dollars>` | Stops at this cost | 2.00 |
| `--turns <number>` | How often the model may be asked, the task included | 4 |
| `--read <path>` | Lets the sandbox read this file or folder too. May be given again | |
| `--write <path>` | Lets it write there too. May be given again | |
| `--network` | Lets it use the network | |
| `--no-sandbox` | The tools and the tests run with all of your rights | |
| `--dry-run` | Shows the command, the settings and the prompt, and starts nothing | |

A task of `-` is read from stdin:

```sh
codeloop --check "make check" --turns 6 --budget 5 - < task.md
```

A task that begins with `-` stands after `--`, as in `codeloop [options] -- "<task>"`.

How a check is run is told in [LEANFT.md](LEANFT.md#your-tests): `tests.php` has 12 seconds, and anything else 120.
Without tests codeloop does one turn and says that nothing was tested.

## The sandbox

The tools, the programs they start and the tests can write only in the project and in a temporary folder of their own.
Of your home folder they can read the project, the folders on your `PATH` and the settings of git and of ft, and they
have no network.
It is the sandbox of `ft-mcp --sandbox`, and [SANDBOX.md](SANDBOX.md) says exactly what it holds back. Claude Code
itself is outside of it, since it has to reach the model.

The tools and the tests do not get the keys of Claude Code: `ANTHROPIC_API_KEY`, `ANTHROPIC_AUTH_TOKEN` and
`CLAUDE_CODE_OAUTH_TOKEN`. They get all your other environment variables, so start codeloop without those that hold
secrets.

A test that needs other files of your home folder, or the network, fails in the sandbox. Open what it needs:

```sh
codeloop --read ~/.rustup --write ~/.cargo --network --check "cargo test" "Add a test for an empty cart."
```

Some things the sandbox does not do:

- The whole project can be written, the tests and `.git` included. A model can make tests pass by changing them, so read
  the changes before you keep them. Look at `.git/hooks`, `Makefile` and the like as well, before you run anything.
- `--read` and `--write` open a path for the tools and the tests alike.
- With `--network` a program can send away whatever it can read.
- On a system without Landlock codeloop does not start. `--no-sandbox` starts it there, and then nothing is held back.

## What it costs

codeloop itself costs nothing, and the model costs what it costs in Claude Code. The amounts are the ones Claude Code
gives for the session. `--budget` is handed to Claude Code as `--max-budget-usd`, which stops it within a turn.
codeloop also starts no further turn once the amount is reached. A request that is under way is still paid for, so the
end can be somewhat above the budget. A turn that was broken off has no price, and the last line then says `without the
last turn`.

There is no limit of time. Set one from outside:

```sh
timeout 30m codeloop --check "npm test" "Fix the failing test."
```

`timeout` sends SIGTERM, which codeloop answers as it does Ctrl-C.

## Calling it from a program or a model

Anything with a shell can call it. It asks nothing, and it reads stdin only for a task of `-`.

| Exit code | Meaning |
|---|---|
| 0 | The model finished, and the tests pass or there are none |
| 1 | It is not done: tests that fail, the budget, the turns, an error of Claude Code, or something missing at the start |
| 2 | The call is wrong, and nothing was started |
| 128 + n | Signal n ended it: 130 for Ctrl-C, 143 for SIGTERM |

The last line of a run on stdout begins with `codeloop:` and ends with the path of the transcript. What went wrong
before the first turn is on stderr.

```sh
if result=$(codeloop --folder ~/shop --check "npm test" -- "$task"); then
	git -C ~/shop diff
else
	printf '%s\n' "$result" | tail -n 1
fi
```

Two runs at once in one project would edit the same files. Give each a copy of its own, such as a `git worktree`.

A session of Claude Code can call it through Bash, to hand a task to another model. A task can take longer than Bash
waits, so let it run in the background.

## The transcript

Each run writes a file into `~/.local/state/ft/codeloop`, which only you can read. It has a line of JSON for each event
of Claude Code, just as it came, the tests after each edit among them, and lines with `"type":"codeloop"` for what
codeloop did: `start`, `send`, `tests` and `end`. It holds what the model read, so it may hold private parts of the
project. Nothing deletes old ones; `uninstall.sh --purge` removes them all.

## What is left behind

The changes in the project and the transcript stay. Processes that the model or the tests left running are killed, and
temporary files are removed, also after Ctrl-C. codeloop does not commit anything by itself.

When codeloop is itself killed with SIGKILL, Claude Code ends with it, but a folder `codeloop-...` stays in the
temporary folder. Tests that are running at that moment can go on until they end by themselves.
