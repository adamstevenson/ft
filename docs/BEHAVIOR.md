# The rules ft holds to

What ft does in the cases where a simpler program would go wrong. The test suites `data`, `edit`, `files`, `search` and
`server` check nearly all of it.

## Everywhere

- A compressed file is read as the text it holds, up to 256 MB, by its first bytes and not by its name: gzip, xz,
  bzip2, zstd, lz4, lzma and lzip. Brotli marks no start, so its name has to end in `.br` and its bytes to be no text,
  save the one byte that stands for an empty file. An lzma file written with unusual settings has to be named `.lzma`.
  No other program is started for any of them.
- Input nested to any depth ends no program for want of stack. Folders, the JSON and YAML of a file, and msgpack, CBOR
  and serialized PHP in `decode` may go as deep as memory allows. The path of a value grows with its depth, so the
  paths of one answer may take 512 MB together: past that `json` refuses the path given, and `diff` compares the files
  as text and not by key. Two limits on depth are set on purpose: 512 levels for the JSON of a message to the server
  and of an HTTP body, and 5 for maps that are keys of one another in `decode`, as each doubles the text it takes.
- A path to be made may have 4,095 bytes, as many as Linux takes, and a name in an archive 16,384. A pattern may have
  200 folders from its first wildcard on, 100 of them `**`, a glob of `--exclude` 100 names with a wildcard, and brace
  lists may stand for 100,000 globs. Anything over these is refused before the work starts.
- A decimal number in JSON is written in its shortest exact form, and an empty object stays `{}`.
- `snapshot` refuses a file name that is not UTF-8.
- `ls --lines` counts regular files only, of any size, UTF-16 and UTF-32 text among them.
- The page text of `http` has the common named entities decoded, not all 2,231 of them.
- `encoding --to-utf8` converts nothing when a byte of any file given is no character of its charset, and names the
  byte. A write that fails stops it, and it says which files were rewritten and which are as they were. `--from` is
  refused without `--to-utf8`.
- `find` and `ls` list a file dated 1970-01-01 00:00 UTC.
- `ft-mcp` answers a call whose arguments are not an object with an error.
- A failure gives the system's own reason ("Permission denied"), and invalid JSON the parser's ("trailing comma is not
  allowed").
- Output that cannot be written, as on a full disk, ends `ft` with exit 1 and the reason on stderr. A reader that goes
  away, as `head` does, is no failure. A stdin that cannot be read is an error and not an empty text.
- A command line given as one text is split as a POSIX shell splits it, and a `#` that begins a word starts a comment.

## Editing

- Every untouched line keeps its line ending, in a file that mixes them too. A new line takes that of the line it
  replaces or follows.
- Line numbers and hints in a batch mean the lines of the original file, whatever the edits before them did. A line
  that an earlier edit changed cannot be addressed again.
- The MCP tool `ft_batch` writes nothing when a key beside the files is a switch misspelled, such as `dry_run`, whatever
  its value. A file of that name takes its edits under it.
- `batch` refuses a file given twice and a `replace` without `with`, says when PCRE gave up, and keeps the indentation
  when the first word of a line is deleted. It reads the file after the batch has arrived. A command `in` the path of
  one of its files is for that one alone.
- `rereplace --window` finds what a line-by-line search finds, `^` and `$` at each line break included.
- `replace`, `rereplace` and `setlines` write text in the charset of a Latin-1 file, and the first two look for it in
  that. `-i` with a letter outside ASCII is refused there. A file with at least as many characters of UTF-8 as stray
  bytes is UTF-8, and keeps those bytes.
- `batch`, `write`, `replace`, `rereplace` and `setlines` refuse a result that would not parse before they write it, and
  the last three then change none of the files of the call. They do not check a file over 16 MB. `--allow-invalid`
  writes the result all the same.
- `replace` and `rereplace` edit a file once however often it is named, and say why a `\r` is not found in a file with
  CRLF. They compare the count with `--expect` before any file is replaced, and call the edit done once all of them
  are. If one cannot be replaced, the error names the files written before it and those that are not.
- `--expand` fills in the placeholders of the text given, not those that a path put into it holds.
- A number such as `--expect 1x` is refused. It does not count as 1.
- An edit fails in a folder that takes no new file, as the target is never written over in place. It keeps setuid and
  setgid, the access control list, and the owner and group as far as the user may. It says when other hard links keep
  the old content or the owner is another, and leaves no temporary file when a signal ends it. A conversion by
  `encoding` does the same, follows a link to its file, and refuses the call for a read-only file. A file that
  `snapshot restore` or `archive` replaces keeps its list, owner and group as well.
- `write` looks again whether a file is there once the content has arrived, gives a new one the mode the umask leaves,
  and makes no folder for content it refuses. A rewrite keeps the byte order mark the file had, and says so,
  unless the new content starts with `#!`.

## Files

- `archive` refuses links that lead through another link, in the archive or on disk, paths below a file of the archive,
  and sparse members of a tar. Of entries with one name the last counts, and a hard link has the content its name stood
  for before it. Modes are extracted less the umask, except to root, and a packed archive replaces another with the
  mode that one had. Sockets are left out and named. A tar is packed by the `tar` program and compressed by ft itself.
  A name such as `a.log.xz` holds one file, which is no pipe or device, and lzip is only read.
- `archive extract` gives files, hard links and folders the time recorded, and reads the folders of a tar made with
  `--listed-incremental`. A name or link target longer than the system takes is refused before anything is written. When
  the disk is full or a member is damaged, it says how much is written already.
- `mkdir` takes `-p`, which changes nothing, and refuses any other flag. A name longer than the system takes, or a file
  met on the way, is refused before a folder is made.
- `cp` and `mv` check each pair against the files as the pairs before it will leave them. They refuse two files for one
  place, a source that an earlier pair moves or replaces, and a source that is the destination under another name, also
  inside a folder that is merged. So `b c, a b` replaces nothing. `cp --force` lets the later of two copies stay.
- A copy keeps modes, access control lists, times to the nanosecond and holes, and a move to another filesystem the
  owner and group too, as far as the user may. A file that `cp --force` replaces keeps its own mode, list, owner and
  group. Where the list cannot be set, the copy stops, as the mode alone would let in others.
  Pipes, sockets and devices are not copied. `write` does not replace a pipe, and `rm` deletes one.
- `mv` renames a folder that holds one it cannot read, and `rm` takes a file named in two spellings once.
- `chmod` leaves a folder its setuid and setgid bits unless the mode names them, as GNU chmod does. With `--recursive`
  it goes into folders the change has opened, and names those that stay closed. Without `u`, `g`, `o` or `a` (`+w`) the
  umask holds back its bits, and a path given twice is changed and counted once.
- `mv` copies and deletes between two mounts of one disk as well, where the system refuses a rename.
- `link` refuses an empty target and one that leads to the link's own place. A target in a folder the user may not
  enter is not called broken.
- `snapshot` refuses an empty id, restores `/`, names what a restore that stopped did and did not restore, and leaves
  nothing of a failed save; what a killed one leaves goes at a save an hour later. It restores nothing through a link,
  and gives a folder made again the mode it had. A file it cannot read is `unread`, not `changed`.
- `tmp` refuses a list of its paths that it cannot read, and leaves it as it is. `tmp clean` exits 1 when a path stays.
- A line break in a file name, in a link's target or in the name of an archive's member is shown as `\n`, so that no
  name can look like a row of its own. The data of a row keep it as it is.

## Searching

- A line on which PCRE gives up, as the pattern takes too many steps, is counted and named, not passed off as no match.
  That holds for `grep`, `tally`, `stats`, `tail`, conditions and `filter`.
- In a pattern `.`, `[^x]` and `\D` take a whole character of UTF-8, and a byte that is no part of one as one of its
  own. `\w` and `\d` mean ASCII, unless the pattern can only be read as UTF-8. One that names bytes, as `\xE9` and
  `[\x80-\xFF]` do, is matched with bytes.
- `grep` names what a walk or a glob met and it could not read, a damaged compressed file and a closed folder among
  them, and searches the rest. A file given by name that it cannot read fails the search. A file that several paths
  reach is searched once.
- `--exclude` keeps `grep`, `find`, `ls`, `du` and `hash` out of the folders a glob goes through too, but not out of
  one the glob names before its first wildcard.
- `grep -C` and `grep --block` stop at `--limit` (100 by default), and `-C` follows `--offset`. `--block` and
  `--multiline` refuse `-v`, `-c`, `-l`, `-o`, `-C` and `--offset`, and `--block` prints a block once, however many patterns
  match in it.
- `grep -w` takes a letter outside ASCII for part of a word, and a curly quote or a dash not.
- A row of `grep` without a repeat tag is unique in its file, unless the file is over 16 MB, which a note says.
- `**` enters folders whose names hold `[`, `]`, `*`, `?` or `\`, and says when it covers only the first 20,000 folders.
- An unreadable rotation of a log is passed over, and a damaged one is read up to the damage. `show` names no earliest
  `ERROR` of rotations when some are numbered and some dated.
- `def`, `outline` and `index` read a compressed file and UTF-16 text as `show` and `grep` do. `def` and `outline`
  refuse a folder and a binary file. `index` does not count a file it could not read, and names it and every folder it
  could not enter.
- A declaration ends where its own language ends it: a quote, a brace or a backslash in a raw text of C++, Rust, C#,
  Swift, Kotlin or PostgreSQL is part of the text, and so is an apostrophe between two tags of JSX. A here-document
  ends at a line that holds its word alone, and a text of Perl such as `qq{...}`, `s{...}{...}` or `"..."` at its own
  end, also lines below. Code in such a text, that of an `s{...}{...}e` too, makes no block. Of `#if` and `#else` each part is read as if the other were not there.
- An SQL statement ends at its `;`, a stored program at the `end` of its block, and either at a `GO` or `/` on a line of
  its own. What an Oracle program declares before its `begin`, other programs too, belongs to it.
- `show` takes one part of a file at a time: line numbers, `--around`, `--from`, `--last` or `--bytes`, and refuses two
  of them, a line number that is none, and `--to` without `--from`. A span ends at the first match of `--to` below the
  line it starts at.
- `secrets` finds keys in UTF-16 and UTF-32 text, and `grep`'s note on matches in other folders counts those in such
  files and in compressed ones.
- `secrets` knows an assignment by a secret word at the end of the name or before a separator (`PASSWORD_PROD`), but
  not where the name goes on to something about the secret (`token_url`). In a folder it passes over a file, folder or
  archive it cannot read whole, names each with the reason and shows what the others hold; for a path given itself it
  fails. A file that two paths reach is read once.
- `decode` recognizes hex, JSON strings and base64url of any length, and calls a time too large when it is. It writes
  the numbers of JSON and of a JWT as they stand there. It picks a format only for a text whose shape shows it, and one
  that any words fit, such as base85, has to be named. `--as` takes several in order. Of a private key it tells the
  kind and the size, and never a part of the key. Of several PEM blocks it reads those that are whole and counts the
  damaged ones, and a JWT whose claims do not decode is reported without them, with exit code 1.
- `decode` takes the `*` of a dump for the rows it stands for, up to 16 MB, and refuses several numbers such as `0x1234`,
  which do not say the order of their bytes. It picks quoted-printable only for what no URL or setting has.
- `decode --as punycode --encode` writes the parts of a name that it encodes in small letters, and refuses one with a
  capital outside ASCII or of more than 63 bytes.

## Data

- Conditions, sums and `stats` read a cell alike: `1,234` and `2k` are numbers. They say how many cells are none.
  `stats` reads `1e5`, `.5` and `1,234` as one number each. A cell with a number past a double (`1e400`) is text;
  `json` shows such a number, and an integer past
  64 bits, as it is written. The hyphen in `shard-12` is no sign.
- The sum, the least and the largest number of `stats` and `table` are exact as written, also for decimals and products
  of columns, up to 36 digits. A sum past that is given to the digits that are sure, with a note on how far off it may
  be. The mean, the deviation and the percentiles of `stats` are doubles. It names a whole
  number that one does not hold to the last digit, and a sum past 1.8e308.
- In a condition, quotes stand around a whole value. `author=O'Brien and city=L'Aquila` is two conditions. The fields of
  an access log take quotes as well (`method="GET"`). `==` is `=`, and in a table or JSON `=~` is `~`. `=` and `!=`
  compare the text, and a note counts the cells that hold the same number written otherwise (`1,200` for `1200`).
  A comma in the text of an access log's field is part of it where no other condition follows: `path=/a,b,status>=200`.
- `tally` and `stats` count a file that several paths reach once, and read a column in all files of a folder or a glob.
  One without a header row is named and left out, and one without the column stops the call.
- `table` rounds a mean to two decimals, or two digits below 0.1, and nothing else, and never cuts a number short. It notes a number of
  more than 36 digits, ranks no values past 100,000 distinct ones, recognizes a repeated header
  with blank names or a byte order mark, and notes a quote that is never closed. The header is the first line that is not blank. With `--by` it shows 50 groups unless
  `--limit` says otherwise, and counts the rest.
- In a time, what is left out is taken from now in the zone it names, so `2 hours ago PST` is two hours ago. A date
  without a time is midnight. Of an hour that comes twice as the clocks go back, a written one is the first, and `time`
  names the second in a note. A time or an age (`--older 3d`) further than about 3 billion years from now is refused,
  and so is a text that PHP reads by splitting a number, as in `99999999999999 days`.
- Percentiles use whole-number ranks. `json` takes paths with escaped quotes, and keys such as `$defs`. A key of
  `--pick` that no value has is no result, and one that some lack is noted. A comma in the quotes of `["x,y"]` parts no
  keys. The column of an error in JSON counts characters.
- `tail` says when it searched only the last 16 MB, and takes a `DEBUG` line for an entry of its own. It reads a log
  from the start that was replaced, has shrunk, or was cut and written again, even one that has since grown longer.
- `diff` lists empty folders that are on one side, says that `.git` was not compared, names lines whose CRLF and LF
  changed places, and shows JSON numbers that differ beyond what a double holds. A change of indentation alone is a
  difference in YAML, Python and the like. In two folders it names what it cannot read, compares the rest and exits 1.
  In a `.env` file a `#` starts a comment only after a blank, so `COLOR=#fff` has a value. An INI section with
  nothing in it is listed as `[name]`. `--git` takes a link for the file it leads to.

## Disk

- `df` and `sys` count used space as df(1) does. `df` with paths has one row for a disk mounted at several places.
- `du`, `find` and a rule of `mv` or `rm` count overlapping paths once, however they are spelled, and such a rule
  selects in the folder a link leads to. `du` counts files dated 1970 or earlier.
- `hash` names what it did not hash, and counts files left out of a comparison up to 500. A file it cannot read does not
  end the answer on the others. It counts hard links once, tells a closed folder from a missing file, and says why
  `--check` could not read one.
- `ps --holding` does not count a working folder as writing. `ps --deleted` lists only files with no name left, and a
  sparse one by its blocks.
- `stat` names UTF-32 and gives an empty file 0 lines. A file is binary when its first 8,192 bytes hold a NUL.
- `find` names at most 5 look-alike endings; `mv` and `rm` by a rule name up to 20 files they left.

## Processes and schedules

- `ps`, `kill`, `service`, `wait` and `env` say how many command lines or names could not be checked because the pattern
  takes too many steps on them. `kill` then signals nothing, and `wait --process-gone` goes on waiting.
- `ps` refuses flags of which one would go unanswered: `--mine` with `--pid`, `--holding` or `--deleted`, `--tree` with
  `--holding` or `--deleted`, and `--detail` with any of these three. A process that has exited and that its parent has
  not collected yet is marked in `--tree` and counted apart in `--mine`.
- `port --connections` counts for a server what its forked workers hold, and `service` takes a socket that a daemon was
  given by its parent for the daemon's own. Of a pidfile it reads the first line.
- `env` also masks a value that holds a setting such as `Password=...`. With a pattern, `--compare` speaks only of the
  variables that match.
- `wait --gone` takes a path for gone only when it is certain: a folder closed to this user hides what is in it, and a
  symlink that leads nowhere is still there. A look at a URL ends with the timeout of the wait.
- `cron` takes the clock changes of a zone as Debian's cron does. An entry whose minute or hour starts with `*` follows
  the clock, so it runs in both of two equal hours. One at a fixed time runs once: in the first of two equal hours, and
  right after the change when its time is skipped. Names of months and days have three letters.

## Network and projects

- `http --paginate` reads every Link header and stops at a page it has read. `http` keeps the digits of long numbers,
  counts its 64 MB limit in unpacked bytes, keeps the user of a URL with `--host`, and decodes a body from the charset
  it declares, whose name it reads as browsers do: `latin1` and `us-ascii` are windows-1252, and `gb2312` is GBK. A byte
  order mark is no part of the body it shows.
- `http` shows an answer that breaks off after its status, says why, and does not save it. A `Host` header and the
  login of a URL go to no other host. A body in an encoding it does not read is shown and saved as it came, with a note.
- `http --save` without `--force` replaces no file, nor one that appears during the download. Where a file can only be
  written over in place, room for the body is made first. Without it the old content stays.
- `reach` closes each connection before it opens the next. Of a name with many addresses it tries 4, and up to 16 while
  none has answered and there is time, and says how many it did not try. `dns` goes on after a type the
  server failed on, and says so. For an alias of a name that does not exist it shows the alias, with exit 2.
- `tls` calls an issuer unknown only when the trust store does not hold it, and gives any other fault of a chain in
  OpenSSL's words.
- `tls` refuses a `--ca-file` that holds no certificate, and takes a host name with a final dot for the same name.
- `git_status` says when the upstream is gone, lists untracked files whatever `status.showUntrackedFiles` says, and
  gives git's reason for a repository that git refuses to read. It does not check for changes inside submodules, and
  names those there are in a note.
- `test` adds up the summaries of several runs in one output, also of different runners. It does not add a
  line called a total that is the sum of others, nor a last one without a name, but always one that names a suite. A
  suite that failed beside a runner such as jest counts with it. It counts planned TAP tests that did not run, and failures no summary counts, as failed.
  Where none is counted but a line sums up failures in words it does not read, as pytest's or Go's, it quotes the line
  and does not say that all passed. That holds for the closing lines of Maven, dotnet, GoogleTest, CTest, prove, Swift
  and Deno too. What tests print themselves counts for nothing where the runner sets it apart, as jest's `console.log`
  blocks and vitest's `stdout |` do, nor does jest's list of open handles.

## Running programs, and the server

- A run ends when the program itself ends, even if something it started still holds its output open, and a timeout
  holds when the program closes its output. What a call is still running ends with the server. What a program that has
  ended left in the background goes on, except in the sandbox.
- SIGTERM, SIGINT and SIGHUP end the server only after it has stopped what a call runs and removed its temporary files.
- Of a long stderr the end is kept, with the number of bytes cut.
- git's exit 129 is "git's code for a usage error". A program that is missing or cannot start is reported under the
  tool's own name.
- When the file for a program's stdin cannot be written, the program is not started. `ft_exec` and `ft_job` resolve a
  program path with a slash in it under `base`; the bare name `php` is the one on PATH.
- `ft_exec` refuses a curl format that may write a file (`%output{name}`) and a header, cookie or URL read from a file,
  and its curl speaks only http, https, ftp, ftps and file. `ft_git` masks every line of a secret in git's config.
- A list where a text belongs is refused: "<name> must be text". `base` may be `/` in every tool.
- `ft_git` refuses every spelling of an option that writes a file or opens a pager.
- `ft_wait` refuses a folder for `in`, and `ft_retry` cuts the timeout of any step that has one to the time left.
- `ft_kill` counts a pid given twice once and follows a linked `base`.
