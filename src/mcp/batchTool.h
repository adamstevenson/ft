#pragma once
#include "ftResult.h"
#include "json.h"

// ft_batch: a MAP keyed by file path, { "<file>": [ {op, anchor, with}, ... ] }, turned into ft batch's stdin
// grammar. The boundary line between edits is made here and checked against the edits, so a caller never sees a
// delimiter.
class batchTool {
public:
	// The body is ft's one JSON line per call, then any "note: " lines. A call that refused a file and changed none is
	// refused with that JSON. One that changed some files and refused others says so in the line above the JSON and is
	// not marked as an error, since Claude Code runs no PostToolUse hook after an error, and the written files would go
	// unchecked.
	static ftResult run(const Json& arguments);

	// Each edit of a call, whichever way its map was given, with its file's whole path as "file".
	static Json::List editsIn(const Json& arguments);
};
