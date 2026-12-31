# The settings of ft

One JSON file holds the settings. ft looks for it in this order:

1. the file that the environment variable `FT_CONFIG` names
2. `$XDG_CONFIG_HOME/ft/config.json`, when `XDG_CONFIG_HOME` is set
3. `~/.config/ft/config.json`

The path in `FT_CONFIG` may begin with `~/`. `ft-mcp` takes a relative one from the folder it is started in, also when
`--sandbox` names another folder.

There is no file after the installation, and then every default applies. Only a file that `FT_CONFIG` names has to be
there when `ft-mcp` starts; `ft tools off` makes it. This one uses every key, and all of them are optional:

```json
{
    "tools": {
        "only": ["read", "edit", "run"],
        "off": ["ft_job"]
    },
    "exec": { "programs": ["cargo", "go"] },
    "relay": "~/bin/my-relay",
    "zone": "Europe/London"
}
```

`ft-mcp` reads the file when it starts. After a change an open session has to reconnect: run `/mcp` in Claude Code, or
start a new session.

## tools: what a model is offered

`only` is a list of the tools that are on. Without it all are on. `off` is a list of tools that are off, and it wins
over `only`. A name in either is a tool, as `ft_kill` or `kill`, or one of six groups. Every tool is in exactly one
group:

| Group | Tools |
|---|---|
| `read` | show grep ls find outline index def stat du hash diff stats tally table json tail secrets git_status pipe |
| `edit` | batch write replace encoding |
| `files` | rm mkdir mv cp chmod link tmp snapshot archive decode |
| `system` | ps port df limits env mem service cron sys whoami time wait kill |
| `network` | http dns tls reach |
| `run` | run exec test git each retry job rs |

`run` alone means the group; the tool of that name is written `ft_run`.

A tool that is off is not in the list the model gets and cannot be called. It cannot be a step of `ft_pipe`, `ft_each`
or `ft_retry` either, and the descriptions, hints and refusals of the other tools do not mention it. The command line
`ft` keeps every command, whatever the file says.

Common sets:

| For | Settings |
|---|---|
| Reading only | `{"tools": {"only": ["read"]}}` |
| Reading and editing, no programs | `{"tools": {"only": ["read", "edit"]}}` |
| All but the network | `{"tools": {"off": ["network"]}}` |

**The groups are not a sandbox.** They decide what a model is offered. With `network` off, `ft_exec` can still run
`curl` or a program that uses the network, and `ft_wait` can still ask a URL. With `ft_exec` off, `ft_job` still starts
programs, and `ft_test` runs any test command it is given, a shell or a script too. To keep a model from running
anything, turn off the whole group `run`. For a real boundary use [the sandbox](SANDBOX.md), the permissions of your
system, or a container.

### Changing it with ft tools

```console
$ ft tools off run ft_kill
/home/you/.config/ft/config.json is written: 49 of the 58 tools are on.
...
$ cat ~/.config/ft/config.json
{
    "tools": {
        "off": [
            "run",
            "ft_kill"
        ]
    }
}
$ ft tools
49 of the 58 tools are on, as /home/you/.config/ft/config.json says.
read
  on   ft_show ft_grep ft_ls ft_find ft_outline ft_index ft_def ft_stat ft_du ft_hash ft_diff
       ft_stats ft_tally ft_table ft_json ft_tail ft_secrets ft_git_status ft_pipe
...
run
  off  ft_run ft_exec ft_test ft_git ft_each ft_retry ft_job ft_rs
$ ft tools on ft_test
/home/you/.config/ft/config.json is written: 50 of the 58 tools are on.
...
$ ft tools off netwrok
ft: "netwrok" is neither a tool nor a group (did you mean "network"?); the groups are read, edit, files, system, network, run, and ft help tools lists the tools in each
```

- `ft tools off` adds to `off`. `ft tools on` takes out of `off`, and adds to `only` when the file has that list.
- `ft tools reset` removes the key `tools`, so that all tools are on, `ft_rs` only with a [relay](#relay-a-program-for-ft_rs).
- All other keys of the file stay. The file is written anew with an indentation of four spaces.

## exec: programs for ft_exec and ft_job

`ft_exec` and `ft_job` run only programs they know: node, npm, npx, python3, composer, make, curl (for reading), jq,
diff, cmp, sort, uniq, comm, tr, date, df, du, which, md5sum and sha256sum. `ft_job` also runs php. `exec.programs`
adds others. Give each by its name alone, as it is found on the `PATH`, without a folder or arguments.

ft refuses some programs because one of its tools does the job, and some, such as `ssh` and `sudo`, because a person
should decide on them. A program you name here runs all the same.

## relay: a program for ft_rs

`ft_rs` hands one command line to a program of yours, as its only argument, and shows what it prints. It is meant for a
script that runs the command on another machine. `relay` is the path of that program and may begin with `~/`. Without
the key there is no `ft_rs`. When the program is not there or cannot be run, `ft-mcp` starts without `ft_rs` and says
so on stderr.

## zone: your time zone

`ft time` and `ft cron` show times in UTC and in your zone. `zone` names it as in the tz database, for example
`America/New_York`. Without it they take the zone of the machine, which is `TZ` in the environment, else
`/etc/localtime`. The dates in file listings are always in the zone of the machine.

The environment variable `FT_ZONE` wins over `zone`, and it changes the dates in listings too. It takes such a name,
an offset such as `+02:00`, or a rule as `TZ` takes it. With anything else a command that shows a date in it ends with
an error.

## A set of tools for one project

Write a settings file for the project, and give it to the server in that project's registration:

```sh
cd /work/shop
FT_CONFIG=/work/shop/ft.json ft tools off run network
claude mcp add --scope local ftmcp -e FT_CONFIG=/work/shop/ft.json -- ~/.local/bin/ft-mcp
claude mcp get ftmcp
```

`claude mcp get` then shows `Scope: Local config (private to you in this project)`. Claude Code prefers this
registration to the one for all projects. To go back, run `claude mcp remove --scope local ftmcp`. The project's file
replaces your own, so repeat in it the keys you want to keep.

`ft-hook` and `leanft` do not see an `FT_CONFIG` that stands in a registration. They read your own file.

## When something in the file is wrong

An unknown or repeated key, a value of the wrong kind, a tool that does not exist and a zone that does not exist are
errors. A spelling mistake thus never leaves a tool on that you believe to be off. Text that is no JSON is an error
too, and the message gives its line and column. With such a file:

- `ft-mcp` does not start. It gives the reason on stderr and as its answer to the client. Claude Code shows only that
  it failed to connect, so run `ft-mcp </dev/null` to see the reason.
- `ft tools` gives the reason and changes nothing. Correct the file, or delete it.
- The hooks go on as if there were no file, and say so on stderr.

`ft-mcp` does not start either, and gives the reason in the same way, when `FT_CONFIG` names a file that is not there,
as after a typing error or a move. Every tool would be on otherwise.

```console
$ echo '{"tols": {"off": ["run"]}}' > /work/shop/ft.json
$ FT_CONFIG=/work/shop/ft.json ft-mcp </dev/null
ft-mcp: the settings file /work/shop/ft.json cannot be used: it has the key "tols", which means nothing there; the keys are tools, exec, relay, zone
```

## Files and variables

| File | What it is |
|---|---|
| `~/.config/ft/config.json` | The settings above |
| `~/.config/ft/review-pass.md` | Your own instructions for the review hooks; see [HOOKS.md](HOOKS.md) |
| `~/.local/state/ft` | What ft remembers between calls, such as how far `ft tail` has read a log, and the transcripts of `codeloop` |
| `ftmcp-nudge-*.json`, `cleancode-nudge-*.json`, `leanft-checks-*.json`, `review-gate-*.json` in `$TMPDIR` or `/tmp` | What the hooks remember of one session. Nothing of ft deletes them |

| Variable | What it does |
|---|---|
| `FT_CONFIG` | Names the settings file, which has to be there for `ft-mcp` |
| `FT_ZONE` | The zone for all dates |
| `XDG_CONFIG_HOME`, `XDG_STATE_HOME` | Take the place of `~/.config` and `~/.local/state` |
| `CLAUDE_CONFIG_DIR` | Claude Code's folder, for `leanft`, `ft-hook` and `uninstall.sh`; without it `~/.claude` |
| `FT_CLI=1` | Before an `ft` command in a session, lets the hook `ftGuard` pass it |
| `REVIEW_GATE=off` | Lets a commit pass the hook `reviewGate`; it is logged |
| `FTMCP_FT_BINARY` | Another `ft` for `ft-mcp` to run, in place of the one built into it |
