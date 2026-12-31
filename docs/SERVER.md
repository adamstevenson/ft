# ft-mcp

`ft-mcp` is an MCP server that offers the commands of ft as tools. A model sends JSON arguments and gets the text ft
prints, so there is no quoting and no here-doc. All of ft is inside the program; it starts no other one for an ft tool,
except `ft-full` for `ft_http` and for zip files. Keep `ft-full` in the same folder.

## Starting it

An MCP client starts the server itself, one for each session, and speaks to it over stdin and stdout. There is nothing
to keep running, no port and no token. For Claude Code, register it once for all projects:

```sh
claude mcp add --scope user ftmcp -- ~/.local/bin/ft-mcp
```

Keep the name `ftmcp`, since `leanft` and `ft-hook` look for tools of that name. The [README](../README.md) has the
form other clients take.

You can try the server without a client. It answers one line of JSON with another:

```console
$ echo '{"jsonrpc":"2.0","id":1,"method":"tools/list"}' | ft-mcp | grep -o '"name":"ft_[a-z_]*"' | wc -l
57
```

`ft-mcp --version` and `ft-mcp --help` answer you and end. Any other argument is refused.

The settings file chooses the tools it offers; see [CONFIG.md](CONFIG.md). The README lists them all.

`ft-mcp --sandbox` holds the server and all it starts to one project; see [SANDBOX.md](SANDBOX.md). Any other argument
is an error.

## Messages

- Each message is one line of JSON-RPC. A line may also hold a list of messages. Each request in it gets its reply in a
  line of its own.
- Calls run side by side, up to 64 at once, and each reply comes as soon as it is ready, under the id of its call. When
  stdin closes, the calls given are finished and answered, then the server ends.
- Of the calls that may run a program, such as `ft_run`, `ft_exec`, `ft_test`, `ft_git` and `ft_pipe`, only a quarter as
  many as the machine has processors run at once, but at least 4 and at most 32. More wait for their turn, and other calls go past
  them. Each server counts its own.
- Writes to one path are made in the order they were sent, and a call that names a path waits for the writes to it that
  were sent before. A write also waits for the calls sent before it that read its path, so these see the file as it was.
- A program and a pipe may read any file: they wait for every earlier write, and a later write waits until they end. What
  a program writes cannot be known, and no read waits for one: send a call that needs a program's result after its reply.
- Where a path leads that an earlier, unfinished call may make a symlink, as `ft_link`, `ft_cp` and `ft_mv` can, cannot
  be known yet: a call that names it waits for every earlier write, and one that writes it holds up the calls after it.
- `ft_wait` holds up no write, as it may be waiting for that very one. Neither does a program that `ft_job` started, once
  the call that started it is answered.
- The server speaks the protocol versions 2024-11-05, 2025-03-26, 2025-06-18 and 2025-11-25. It answers a client that
  asks for another one with the newest of these.
- A number or a boolean may come as text, `"5"` or `"false"`. A text that is neither, such as `"5m"`, is refused before
  anything runs, and so is a fraction where a whole number belongs.
- When the client takes a call back with `notifications/cancelled`, what it runs is stopped and it gets no reply. Other
  calls run on. One that still waits for its turn never starts.
- A ping is answered at once, whatever runs.
- A call without `base` works in the folder the server was started in, which is the folder of the session.
- `ft_run`, `ft_exec`, `ft_test`, `ft_wait` and `ft_rs` run as long as their `timeout` allows.
- What a call is still running ends with the server. A process that a finished program left in the background goes on,
  except in the sandbox. `ft_job` is for programs that are meant to go on.

## Which tools Claude Code loads

Claude Code loads the full description of a tool only when it is needed. `ft-mcp` marks seven as always loaded:
`ft_show`, `ft_write`, `ft_ls`, `ft_find`, `ft_grep`, `ft_batch` and `ft_pipe`. A model loads another with ToolSearch
before it calls it directly, or names it in a step of `ft_pipe`, which needs no loading.

## ft_pipe

`ft_pipe` runs several tools in one call. Each step names a tool without its `ft_` and gives that tool's arguments.

- A step without `pipe` stands alone and shows its output. A line of `----` separates it from the one before.
- `pipe: "text"` gives a step the output of the one before, as its stdin or as the file it reads.
- `pipe: "files"` gives it the files that output names, or one item a line for lists such as `urls` and `targets`.
- `as: "name"` keeps an output, and `from: "name"` reads it in a later step. The names end with the call.
- A step that finds nothing ends its chain and says so. The other chains still run.

```mcp
ft_pipe {"base": "/work/shop", "steps": [
  {"tool": "grep", "files": ["access.log"], "pattern": "POST", "as": "posts"},
  {"tool": "tally", "from": "posts", "field": "status"},
  {"tool": "stats", "from": "posts", "field": "bytes"}]}

3 segments: 3 answered
# grep POST as posts
3 matching lines in access.log
...
(saved as posts: 3 lines; read it with from:"posts")
----
# tally < posts — 3 lines in
3 values of status from 3 access-log lines, 2 distinct
      2  500
      1  502
----
# stats < posts — 3 lines in
3 values of bytes from 3 access-log lines
count   3
sum     265
...
```

`batch`, `write`, `replace`, `rm`, `rs` and `pipe` cannot be steps, and neither can `ft_git` with a command that
writes. Edits and commits so stay calls of their own, which hooks can see. `ft_each` and `ft_retry` take one step and
follow the same rules.

A program's reply shows the first 20,000 bytes of its output and says how many it cut. The next step, `filter`, and
`until_pattern` of `ft_retry` read all of it, up to 16 MB.

## Answers

- The answer starts with a sentence that says what was found or done. Notes begin with `note:`. One that
  advises another call is not repeated for each call that earns it; one with a new fact comes each time.
- `filter` is a regular expression. Only the lines that match it stay, and the first line, which sums up. Every tool
  takes it but those that answer with what they changed: `ft_batch`, `ft_write`, `ft_replace`, `ft_rm`,
  `ft_mv`, `ft_cp`, `ft_mkdir`, `ft_chmod` and `ft_link`.
- Where most blocks of a long answer of `ft_grep` or `ft_show` are alike, their lines are given once, with the words
  that differ for each block.
- When `ft_batch` writes some files and refuses others, the answer begins with `REFUSED IN PART` and names those it did
  not write. It is no MCP error, because Claude Code runs no hook after an error and the written files would go
  unchecked. When nothing was written it is an error.

## What ft_exec and ft_git refuse

`ft_exec` runs one program without a shell, from the list in [CONFIG.md](CONFIG.md). Of curl it takes only the options
that read. The list keeps a model to known programs and is no security boundary: node, python3, make and npm run any
code.

`ft_git` runs commands that read, and `add`, `restore` and `commit`. It refuses push, pull, fetch, reset, checkout,
rebase and merge, which are for a person, and every option that writes a file or opens a pager.

## The environment of a program

`ft_run`, `ft_exec`, `ft_git` and `ft_rs` give a program `PATH` and `HOME`, and with `--sandbox` the variables of the
sandbox, but no others of the server. `ft_test` and `ft_job` hand on the whole environment the server was started with.
A program that needs `DATABASE_URL`, `NODE_ENV` or a locale therefore runs in these two. This is no protection: a
program can read the server's environment from the system.

## Where the descriptions come from

The name, description and parameters of the 50 tools that are commands of ft come from the command itself, from its
`spec()` in the source. The help text and the option parser use the same one. `ft schema` prints them all as JSON, and
`ft schema grep` one of them. The other eight tools are defined in `src/mcp`.
