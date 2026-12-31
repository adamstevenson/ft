# ft-hook

Claude Code can run a program before or after a tool call and when a turn ends. Such a program is called a hook.
`ft-hook` contains seven of them, and it writes them into Claude Code's settings and takes them out again. They need
`ft-mcp` registered as `ftmcp`, because they watch the tools of that name. Two more hooks belong to `leanft`; see
[LEANFT.md](LEANFT.md).

| Hook | When | What it does | On with `ft-hook on` |
|---|---|---|---|
| `ftGuard` | before a Bash command | Refuses one that edits a file in place with sed, perl, awk or python, or writes one from a here-doc | yes |
| `searchGuard` | before a Bash command | Refuses a `ugrep` pattern whose bounded repeats would take gigabytes of memory | yes |
| `ftNudge` | after an ft tool | Says once a session each: read files together, edit in one batch, do not read again before an edit | yes |
| `reviewGate` | before `ft_git` | Holds a commit of code until a model's review of the diff passes | by name |
| `cleanCodeLint` | after an edit | Checks one house style in the text the edit wrote | by name |
| `cleanCodeNudge` | after an edit | Says once a session each: review the change before calling it done, and this edit is mostly comment | by name |
| `cleanCodeGate` | when a turn ends | Holds the turn for findings of `cleanCodeLint`, then for a model's review of the code the turn touched | by name |

An edit is a call of `ft_batch` or `ft_write`. What `ft_replace` changes is neither checked by `cleanCodeLint` nor held
by `cleanCodeGate`, because its call does not say what it wrote. `reviewGate` sees it in the commit.

## On and off

```console
$ ft-hook on
ft-hook (global): on: ftGuard, searchGuard, ftNudge
  settings: /home/you/.claude/settings.json. Sessions that start from now on have the change.
  left as they are, since they hold to one house style or cost something:
...
$ ft-hook on reviewGate
ft-hook (global): on: ftGuard, searchGuard, reviewGate, ftNudge
...
$ ft-hook off ftNudge
ft-hook (global): off: ftNudge
...
$ ft-hook status
ft-hook (global), /home/you/.claude/settings.json:
  [x] ftGuard         PreToolUse   refuses a Bash command that edits or writes a file past ft
  [x] searchGuard     PreToolUse   refuses a ugrep pattern that would take gigabytes of memory
  [x] reviewGate      PreToolUse   holds a commit of code by ft_git until a model's review passes
  [ ] ftNudge         PostToolUse  tells the model once how to do the same with fewer calls of ft
  [ ] cleanCodeLint   PostToolUse  checks one house style in what an edit wrote: tabs, lowerCamelCase, no ternary
  [ ] cleanCodeNudge  PostToolUse  reminds the model once of the Review Pass, and of too many comments
  [ ] cleanCodeGate   Stop         holds the end of a turn for that style, then for a model's review of the code
...
$ ft-hook off
ft-hook (global): off: ftGuard, searchGuard, reviewGate
...
```

- `ft-hook on <hook>...` and `ft-hook off <hook>...` take one name or several. `ft-hook off` without a name takes out
  all seven.
- `--project <folder>` changes `<folder>/.claude/settings.json` in place of your own settings. Do not commit that file
  then: its entries name `ft-hook` by its whole path on your machine.
- `--dry-run` shows the file as it would be and writes nothing.
- `ft-hook status <hook>...` exits 0 when those hooks are on. Without a name it exits 0 when any is on.
- When `ftmcp` is not registered with Claude Code, `on` and `status` say so and print the command that registers it.

Your other settings and hooks stay as they are. So does a command of yours that runs one of these hooks and does other
work too: `ft-hook off` shows it, leaves it on and exits 1, so take the hook out of it by hand. Writing a file counts as
other work, and so does anything `ft-hook` cannot read for certain, and a program of yours that is given the hook to
run, as in `my-log ft-hook ftGuard`. `env`, `nice`, `nohup` and `timeout` before the hook do not count. Before each
change the file is copied to `settings.json.bak-ft-hook-<time>` beside it.

The entries name `ft-hook` by its whole path. If you move the program, run `ft-hook on` again, which renews them. It
does not change a command of yours that does other work too, even beside an entry it renews, so correct the path there
by hand. `ft-hook status` names
a program that is not there and says which of the two to do.

`ft-hook off` takes out these hooks whichever `ft-hook` they call. With `--calling <program>` it takes out only those
that call that one, and `uninstall.sh` uses this to leave the hooks of another installation. Give `--calling` once more
for each other path of the program.

## What the guards let through

`ftGuard` names the ft tools for editing that are on. If you turned all of them off in the settings of ft, it names
none, and lets the editing commands of the command line `ft` pass. Otherwise it refuses those too and sends the model
to the MCP tools, unless `FT_CLI=1` stands before the command. It does not judge what runs on another machine through
`ssh`, or through the program that `relay` names in the settings of ft, but it does judge the rest of such a command.
What counts as running there is the words behind `ssh h`, a here-doc of `ssh`, and one that `cat` hands to it, as in
`cat <<'EOF' | ssh h bash`. A text that reaches `ssh` in another way is still judged: through `"$(cat <<'EOF' ...)"`,
`echo ... | ssh h bash` or `{ ...; } | ssh h bash`. So is a command for another machine inside `bash -c "..."` when
the text holds a `$` or a backtick, since the value may change what the inner shell runs here, and when it holds both a
backslash and a `'`.

A pipeline with a here-doc is refused when `tee` writes a file in it, or when it has a `cat` and a `>` to a file. The
output of a program may be saved, as in `python3 - <<'EOF' | tee out.txt`, when the here-doc is the code for
`python`, `php`, `node`, `ruby`, `perl`, `lua` or `Rscript`, or the input of `curl` or of a database client such as
`psql`. When a script, code or a module is named, as in `python3 run.py` and `perl -pe 1`, the here-doc is data that may
be handed on, so this is refused. So is `tee` behind any other program that gets one, such as `sort`, `jq` or `bash`.
Use `> out.txt` there.

The message of a commit may name any command when it comes from a quoted here-doc (`<<'EOF'`), through
`git commit -F -` or `git commit -m "$(cat <<'EOF' ...)"`, and so may what `ft` reads from one. The commands beside it
are judged. Where `ftGuard` cannot tell how bash reads a command, it leaves nothing out and judges all of it.

`searchGuard` refuses a call of `ugrep` when the upper bounds of its repeats such as `{0,220}` add up to 32 or
more. The option `-P` makes `ugrep` search the same pattern in little memory, and the refusal says so.

## The reviews

`reviewGate` and `cleanCodeGate` start `claude -p` with the model Haiku. **This costs money or quota at every commit,
or at the end of every turn that changed code.** The reviewer sees the whole change at once and can look up other code
with the reading tools of ft. It cannot change anything. Of a file over 12 KB it sees the changed parts with the code
around them, and is told so.

- Only a bug or a security problem holds a commit or a turn.
- A review that could not run within 3 minutes holds nothing. It is logged in `~/.claude/review-gate-skips.log` or
  `~/.claude/clean-code-gate-skips.log`.
- `cleanCodeGate` lets the turn end after three holds in a row. It passes over a change of fewer than 10 lines in one
  file, and files outside the working folder.
- `REVIEW_GATE=off` in the environment of Claude Code lets commits pass `reviewGate`, and this is logged.
- `reviewGate` does not review a file whose changes git does not show as text, nor one whose changed lines are all
  longer than 2,000 bytes, as in build output. It names such a file on stderr and in its log. In other files it shows
  the reviewer the first 2,000 bytes of such a line.

The reviewer and `cleanCodeNudge` work from a list of things to look for. To use your own, write it into
`~/.config/ft/review-pass.md`.

Code means files that end in php, class, js, mjs, ts, vue, scss, css, c, cc, cpp, cxx, h, hh, hpp or hxx. `reviewGate`
also takes a file without an ending whose first line names php or node.

## The house style

`cleanCodeLint` looks only at the text an edit wrote, never at the rest of the file. These findings hold a turn when
`cleanCodeGate` is on:

- a line that is indented with spaces and not with tabs
- an opening brace on a line of its own, except in C and C++
- a one-line `if` with braces around its one statement and no `else`
- a ternary, except in the page around `<?php ... ?>`, in the template of a `.vue` file and in a type of TypeScript
- a closing `?>` at the end of a PHP file

It only mentions names after the words `function` and `class` that are not in lowerCamelCase (a class `FooBar` too),
debug output left in the code, and comparisons with `true` or `false`. It does not look at the names of variables, or of
functions declared without the word `function`. It passes over lines of more than 2,000 bytes, which no person writes.
The rules cannot be changed, so leave these hooks off if your code follows another style.

## Without Claude Code's settings

`ft-hook <hook>` reads the event as JSON on stdin and prints its answer, or nothing. It exits 0 whatever happens: input
it cannot read lets the session go on, with a line on stderr.

```console
$ echo '{"tool_name": "Bash", "tool_input": {"command": "sed -i s/a/b/ notes.txt"}}' | ft-hook ftGuard
{"hookSpecificOutput":{"hookEventName":"PreToolUse","permissionDecision":"deny","permissionDecisionReason":"ft-guard: in-place file editing with sed, perl, awk or python is turned off here. ..."}}
```
