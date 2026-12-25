# Building, testing and changing ft

## The programs

| Program | What it is |
|---|---|
| `ft` | Every command |
| `ft-full` | `ft` with libcurl and libzip. `ft` turns itself into this program for `http` and for zip files, because loading those libraries takes longer than `ft` needs to start. It has to be in the folder `ft` is in |
| `ft-mcp` | The MCP server, with all of `ft` inside |
| `ft-hook` | The hooks for Claude Code, and the switch for them |
| `leanft` | The switch for the agent lean-ft, and its two hooks |
| `codeloop` | Runs Claude Code on one task until the project's tests pass. It starts `ft-mcp`, and is itself the hook that runs the tests |

## make

    make -j"$(nproc)"           # all of them, into build
    make install                # into ~/.local/bin; PREFIX=/usr/local for another place
    make install PARTS="ft mcp" # some of them: ft, mcp, hook, leanft, codeloop
    make uninstall              # removes the programs; uninstall.sh also takes them out of Claude Code's settings
    make check                  # builds, then runs every test
    make dist                   # build/ft-<version>.tar.gz, the last commit without its history
    make clean

`make install` and `make uninstall` handle files only, and take `DESTDIR` as well. When Claude Code's settings still
have entries of a program that `make uninstall` removed, it says so. `ft-full` comes with `ft` and with
`ft-mcp`. After a change of the compiler, of a build option or of a library that goes into the programs, make compiles
everything again. Give `make install` the options you built with, or it builds again without them.

| Library | For |
|---|---|
| PCRE2 | regular expressions |
| OpenSSL 3.0 or newer | hashes, TLS certificates |
| zlib, liblzma, bzip2, zstd, brotli | the format of each; lz4 needs no library |
| libcurl | `ft http` |
| libzip | zip files |
| yyjson 0.12.0 | reading JSON; it is in `thirdParty/yyjson` |

All but libcurl and libzip go into the program when their static archives are installed. `ft` and `ft-mcp` then run on
a machine that has only the C library, and are about 15 MB each. `make STATIC=no` links everything as shared libraries,
and the programs are about 5 MB each.

The programs have been built without warnings with g++ 14, g++ 13 and clang 19 on Debian 13.

## Portability

The code uses the C++20 library and POSIX. What only Linux has stands behind `#ifdef __linux__` in `src/support`: the
sandbox (`fileWalls`, `callFilter`, `sandboxSupervisor`), which says on another system or processor that there is none,
and a few lines of `process` that do without it elsewhere. The
commands that describe processes and the machine read `/proc`, which only Linux has: `ps`, `kill`, `port`, `limits`,
`env` of a process, `mem`, `service`, `sys` and the process conditions of `wait`. On another system they say so in one
sentence. The Makefile has the settings macOS needs, but nobody has built ft there.

Some commands use other programs, and do without when they are missing: `php`, `node`, `python3`, `bash`, `zsh` and
`ksh` check the syntax of what an edit writes, `git` answers for `git_status` and `diff --git`, and `tar` packs
archives.

## Tests

    make check                      # build, then every test
    build/ft-tests                  # every test, as many at a time as there are processors; --jobs=4 for fewer
    build/ft-tests unit hunt        # the suites you name; --list names all tests, --bin=<folder> tests another build
    build/ft-tests "unit/http"      # the tests of a suite with that in their names; --times shows the slowest
    make build/ft-tests-edit        # a program with one suite, ready sooner after a change

The tests are C++ in `tests/suites/<suite>`, over the library in `tests/support`. Most run the built programs from
outside, as a person or Claude Code does. Each test runs in a process of its own, with its own folder, temporary
folder, state and settings, so any number of them run at once; one marked `company::none` runs alone. No test asks a
model or touches your `~/.claude`.

The folders of the tests lie in `$TMPDIR` or `/tmp` and are removed, also after Ctrl-C. Programs have to run from there,
and its path may have no space; the runner says so where that is not the case.

A test has to hold on a busy machine. What once took too long is held to seconds of a processor, with `processorLimit`,
`inTime` or `mcpClient::measured`. A test of a wait leaves a wide gap between what is right, a second or two, and what is
wrong, a minute.

They need git, curl, python3, openssl, node, jq, xz, bzip2 and zstd. What needs `php`, `lz4` or `brotli` is left out
where that is missing.

| Suite | What it checks |
|---|---|
| `unit` | Every command |
| `mcp` | Every tool of the server |
| `settings` | The settings file, `ft tools`, and that a tool that is off is not mentioned |
| `conformance` | Each tool's own examples, against the one shape all answers have |
| `documents` | The examples in the README and in docs: that a command prints what they say |
| `install` | `install.sh`, `uninstall.sh`, `make install`, `make dist` and `make check-release`, with small stand-in programs |
| `data`, `edit`, `files`, `search`, `server` | The rules in [BEHAVIOR.md](BEHAVIOR.md) |
| `defects`, `hints` | What models got wrong, and the notes that point to a better call |
| `gauntlet1`, `gauntlet2`, `hunt`, `hunt2`, `redhunt` | Odd shapes of edits |
| `stress`, `stress2`, `largeFiles` | Size, speed and little memory; files over 2 MB, which several threads read |
| `deepInput` | Input of up to 200,000 levels, folders 1,900 deep and patterns of many parts, in programs with 512 KB of stack |
| `formats`, `alikeBlocks` | The blocks and outline of each kind of file, and blocks that are nearly the same |
| `compression`, `decode` | Every compression format and every format of `decode`, against other programs and texts they wrote |
| `hooks`, `leanft` | The programs of those names |
| `codeloop` | The program, with a stand-in for `claude` written in Python that plays the turns a test gives it. The tests of the sandbox are left out where the kernel has no Landlock |
| `sandbox` | What a process in the sandbox can reach, and `ft-mcp --sandbox`. Left out where the kernel cannot do it |
| `support` | `src/support` against 2,818 answers of PHP 8.5, recorded in `tests/fixtures/phpAnswers.jsonl`, and with files, streams and programs that fail |
| `testLibrary` | The library of the tests |

A test is a function that takes a `testCase` and lists itself in a `testGroup`; `tests/support/testCase.h` describes
both. Checks go on after one that fails, and the runner ends with `N passed, N failed`.

An example in a document is tested when its block is marked `console` or `mcp`. `tests/suites/documents/examples.cpp`
says how to write one.

## The source

| Folder | What is in it |
|---|---|
| `src/support` | Text, regex, JSON, numbers, dates, files, processes, threads, and the settings file |
| `src/support/compression` | A codec for each compression format, and the table of them |
| `src/ft/core` | The command table, flags, the report every command writes, git queries |
| `src/ft/format` | What ft knows of each kind of file: `fileFormat` with a class per format, the block styles and the syntax checks. To add a format, write its class, list it in the `add...` function of its file and give it a sample in `tests/suites/formats` |
| `src/ft/<area>` | One folder per area. A command is a class inside its .cpp, made by its function in `core/commands.h`. A class that another area uses has its own header |
| `src/ft/codecs/formats` | The formats of `decode`. To add one, give its group a `textCodec`, and `encodedText` its place in the order of detection |
| `src/full` | What needs libcurl or libzip |
| `src/mcp` | The MCP server |
| `src/hooks` | The hooks, and the code that changes Claude Code's settings |
| `src/leanft` | The pieces of leanft, and `lean-ft.md`, the text of the agent, which is built into the program |
| `src/codeloop` | codeloop: the session with Claude Code, the tests between its turns, and the policy that decides what follows |
| `src/programs` | The `main` functions |

To change the description of a tool or add an option, edit `spec()` in its command. The help, the option parser and the
server follow. A new tool also needs a group in `src/support/toolGroups`. A text that sends its reader to another tool
goes through `src/support/toolMentions`, which leaves it out when that tool is off.

Style:

- Tabs, a brace at the end of the line, `if(x) return;` without braces, lowerCamelCase, no ternary, lines of at most
  120 characters.
- An error is `fail("message")`. There is no `throw`, `try` or `catch` outside `fail.cpp`; `failureOf()` is for the
  places that must go on after one.
- Every git call that ft makes for itself goes through `core/gitQuery`, so a repository cannot make ft run a program. A
  filter set in the repository's own config is left out too: a file it converts can then show as modified.

Things that go wrong easily:

- `for(auto& x : Json::parse(t).value.items())` reads freed memory. Give the parsed value a name first.
- A function that calls itself for each level of its input crashes on deep input. Use `descent` to walk folders,
  `leafWalk` for the leaves of a `Json`, or a vector of what is still open; else set a limit and refuse what goes past
  it.
- `Json` holds a copy of every value. To look at a large document, use `jsonDocument`; its `jsonValue`s must not
  outlive it.
- A `string_view` from `nextLine()` or `chunk()` is good only until the next call on the stream.
- `parallelWork` and `fileStretch` run their work in several threads. A `static` that such work writes to has to be
  `thread_local`.
- `text::part` is PHP's `substr`. `std::string::substr` ends the command with an error when the start is past the end.
- A `static const std::string` in one file is not ready while another file's statics are made. Use a function or
  `inline const`.
- A pattern in a `const std::string` is compiled once; a literal passed to `regex::` is looked up on every call.
- A search that finds nothing may have been given up on. Ask `regex::lastFailed()` before saying there is no match.

## Speed and memory

`make build/ft-bench`, then `build/ft-bench --against=<folder of another build>` times two builds on files it makes: a
log of two million lines (133 MB), a JSON file of 24 MB and a tree of 20,000 files. It takes `--runs=5` and
`--only=grep`. The two builds take turns. While other programs are busy, compare in both orders, or on one processor
with `taskset -c 3`, where a difference of a few percent shows. On a machine with 40 processors:

| | Time | Memory |
|---|---|---|
| start and print the help | 2 ms | 6 MB |
| `show` three lines | 3 ms | 7 MB |
| one value of 24 MB of JSON | 157 ms | 112 MB |
| `grep` the log for a rare text | 21 ms | 12 MB |
| `grep -c` a regex in the log | 83 ms | 23 MB |
| `grep -r` over the tree | 53 ms | 13 MB |
| the last lines of the log | 22 ms | 12 MB |
| `replace --dry` on every line of the log | 202 ms | 9 MB |
| `replace` of a text the log does not have | 59 ms | 7 MB |
| `tally` a field of the log | 67 ms | 13 MB |
| `stats` of a field of the log | 103 ms | 45 MB |
| `find` by name in the tree | 123 ms | 14 MB |
| `hash` the tree | 169 ms | 20 MB |

`grep`, `tally`, `stats` and `show` read a file over 2 MB in stretches, in up to 16 threads, and `grep -r` and `hash`
read many files at once. A small job starts no thread, and a process held to little memory (`ulimit -d`, `-v`) starts
fewer.

An edit holds its result in memory up to 1 MB. A larger one goes to a temporary file beside the target as it is made.
`ft-mcp` passes the output of one pipe step to the next in memory.

`show` holds only the lines it prints, and of a line over 256 KB only the start. `grep`, `tally` and `stats` hold a
line whole while they search it, so a line of 5 GB takes 5 GB. `batch` holds a file twice, as it was and as it becomes.
`show` with `--around` or `--from` reads the whole file into memory.

## A release

1. Set the version in the file `VERSION`. `ft --version`, the server and the archive take it from there.
2. Run `make check`.
3. Write the words that must not be published, such as names of private projects and hosts, into `.private-words`, one
   regular expression a line. Git ignores the file. `make check-release` shows every line that holds one of them.
4. Commit, then run `make dist`. It packs the last commit, refuses when there are uncommitted changes, and runs
   `check-release` first when `.private-words` is there.
