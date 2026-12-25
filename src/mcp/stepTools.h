#pragma once
#include "ftResult.h"
#include "json.h"
#include "toolStep.h"

// ft_each: one step run once per item, in place of `for x in ...; do cmd; done` and xargs. The items come from a list,
// from files and globs, or from text one item per line, which is how ft_pipe hands it a previous step's data or files.
// A placeholder such as {item} in the step's arguments takes each item. The answer counts what happened first, then
// gives a row per item and the whole output of each failure, since a failure is what the reader acts on next; a success
// shows its first line only.
class eachTool {
public:
	explicit eachTool(toolStep step) : step(std::move(step)) {}
	// The verdict counts what happened. The data is every call's data in order, as a shell loop hands the next command
	// all of its output.
	ftResult run(const Json& arguments) const;

private:
	toolStep step;
};

// ft_retry: one step run again until it works, in place of `until cmd; do sleep 2; done` and `timeout 60 bash -c ...`.
// It works when it exits 0 or, with until_pattern, when its output matches. Waits start at interval and double, so a
// slow start is not hammered, and the whole retry stops at its timeout: a program step's own timeout is cut to what is
// left, so one attempt cannot outlast the budget. Giving up is an answer, not an error: the condition was not met. The
// reply says what each failed attempt said, so no attempt need be made again by hand to see it.
class retryTool {
public:
	explicit retryTool(toolStep step) : step(std::move(step)) {}
	ftResult run(const Json& arguments) const;

private:
	toolStep step;
};
