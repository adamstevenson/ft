# ft against the built-in tools: cost, time and accuracy

Claude Code did the same 41 tasks twice: once with its built-in tools (Read, Edit, Write, Bash and the rest), and once with
the ft tools in their place. Eight models took part, which gives 1,272 sessions on each side.

| All 1,272 pairs | Built-in tools | ft | Difference |
|---|---|---|---|
| Right at the first try | 1,180 (92.8%) | 1,239 (97.4%) | 59 more |
| Right in the end, after at most two corrections | 1,248 (98.1%) | 1,271 (99.9%) | 1 miss instead of 24 |
| Cost of one right answer | $0.801 | $0.453 | 43% less |
| Time to one right answer | 145 s | 91 s | 38% less |
| Tool calls in a session | 25.2 | 9.1 | 64% fewer |
| Tokens read in a session | 915,000 | 288,000 | 69% fewer |

**What to expect on an ordinary task.** The averages above include a few tasks on which the built-in tools do very badly. In
the middle pair of the 1,272, ft cost 17% less and took 19% less time. It was the cheaper side in 69% of the pairs and the
faster side in 69%.

## Editing files

This is where the difference is largest. 442 pairs, on 17 tasks:

| Editing | Built-in tools | ft | Difference |
|---|---|---|---|
| Right at the first try | 370 (83.7%) | 421 (95.2%) | 51 more |
| Right in the end | 420 (95.0%) | 441 (99.8%) | 1 miss instead of 22 |
| Cost of one right answer | $1.582 | $0.674 | 57% less |
| Time to one right answer | 288 s | 148 s | 49% less |
| Tool calls in a session | 47.6 | 7.8 | 84% fewer |

Two of the 17 tasks change lines in the middle of hundreds of identical ones. Edit has no way to name a line by its number,
so the models pasted long runs of text or wrote the whole file again. Without these two tasks, ft costs 34% less and takes 13%
less time for one right answer.

The other 24 tasks ask questions about files, logs, archives, processes, networks and git history, or give small chores.
There, ft costs 17% less and takes 17% less time, and both sides are nearly always right.

## By model

Cost and time are for one right answer. Sonnet 5.6 and Opus 5.6 have 181 pairs, Haiku 4.5 has 35, and the others have 175.

| Model | First try right, built-in | First try right, ft | Cost, built-in | Cost, ft | Cost change | Time, built-in | Time, ft | Time change |
|---|---|---|---|---|---|---|---|---|
| Haiku 5.5 | 157 | 169 | $0.108 | $0.026 | -76% | 154 s | 80 s | -48% |
| Sonnet 5.6 | 176 | 181 | $0.182 | $0.142 | -22% | 41 s | 31 s | -24% |
| Opus 5.6 | 180 | 181 | $0.322 | $0.264 | -18% | 43 s | 32 s | -26% |
| Fable 5.2 | 174 | 174 | $0.966 | $0.721 | -25% | 103 s | 70 s | -31% |
| Haiku 4.5 | 18 of 35 | 26 of 35 | $0.459 | $0.206 | -55% | 165 s | 93 s | -44% |
| Sonnet 5 | 150 | 161 | $0.887 | $0.365 | -59% | 235 s | 145 s | -38% |
| Opus 4.8 | 162 | 172 | $1.825 | $0.976 | -47% | 299 s | 209 s | -30% |
| Fable 5 | 163 | 175 | $1.439 | $0.744 | -48% | 155 s | 70 s | -55% |

## Where ft does not win

| Task | Cost with ft | Time with ft |
|---|---|---|
| Edits full of quotes and backslashes, given as exact blocks | 14% more | 44% more |
| Questions about the history of a git repository | 14% more | 33% more |
| Copying, filing and deleting files | 4% more | 6% more |
| Restarting and stopping services | 5% more | 13% less |
| Checking a folder against a security policy | 4% more | 2% less |
| Moving and sorting blocks of code | 29% less | 47% more |
| A small edit with exact blocks | the same | 29% more |
| A small edit described in words | 12% less | 15% more |
| Bug fixes described in words | 26% less | 14% more |

## How it was measured

- **Same conditions.** Both sides of a pair had the same prompt, files, model and version of Claude Code (2.1.357 or 2.1.358),
  with an empty configuration: no personal settings, plugins or instructions. The ft side had the ft tools and not the
  built-in file and shell tools.
- **Which pairs there are.** 35 tasks were done by every model at each of its effort levels, from low to max. Haiku 4.5 has
  one level. Six newer tasks were done by Opus 5.6 at high effort and Sonnet 5.6 at low effort.
- **What counts as right.** The finished files have to match the expected ones byte for byte. An answer that was wrong got up
  to two more rounds, in which the model was told what differs. The cost and time of these rounds are included.
- **Cost of one right answer** is the cost of all sessions, the failed ones included, divided by the number that ended right.
  Costs are what Claude Code reports, at list prices.
- **Time** is the length of the session on the clock: the model's thinking and writing, and the tools at work.

## What to keep in mind

- **ft was developed with these tasks.** Its author wrote them and used many of them to find out what to improve. Your own
  work will differ, so treat the numbers as a guide.
- **Each pair counts once.** The totals rest on many sessions, but the result of a single task can be chance. The six newer
  tasks were run on several versions of ft, and the newest version is the one that counts.
- **The two sides did not always run at the same minute.** For 1,260 pairs they started together and the ft side finished
  first. For the 12 pairs of the newer tasks the built-in side ran ten hours earlier. Overall the models wrote about 5%
  faster in the ft sessions, which explains a small part of the difference in time.
- **About half of the first-try misses of the built-in tools have one cause.** Edit and Write dropped spaces at the ends of
  lines and reported success. If trailing spaces do not matter to you, the two sides are closer in accuracy.
- **One task was unclear.** It did not say that a new file has to end with a newline. Both sides had the same text.
- **ft has changed since.** 1,260 of the pairs were made before several hundred fixes that followed from them and from a code
  review. The 12 pairs of the newer tasks include the fixes made up to that review.
