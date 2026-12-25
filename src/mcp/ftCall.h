#pragma once
#include "ftResult.h"
#include "json.h"
#include "text.h"

#include <string>

// An ft command's call made from a tool's arguments. Most tools are driven by their spec: the flags in its order, then
// -- and the positionals, with the stdin payload beside them. ft_show and ft_batch, whose shape is not a list of flags,
// have callers of their own (showTool.h, batchTool.h) that build on the same parts.
class ftCall {
public:
	// The call's result; one that failed is an error, one that found nothing is an answer. tool is an entry of
	// ftSchema::tools().
	static ftResult answer(const Json& tool, const Json& arguments);
	// Any call's result with its exit code, whatever that is.
	static ftResult outcome(const Json& tool, const Json& arguments);

	// One ft call in record mode, whatever its exit, its paths shown relative to a folder ('' for whole). A call that
	// printed no record at all answers with what it printed.
	static ftResult recorded(const std::string& shownBase, const Strings& command, const std::string& input = "");
	// A failed call is an error with what ft said, or its exit code when it said nothing. okExits lists the exits beside 0
	// that are answers.
	static void requireAnswer(const ftResult& result, const Json& okExits = Json());

	// A refusal in the command line's words, with the parameters named in place of its flags: "--timeout takes" says
	// timeout, "pass --parents" says parents=true. parameters are the tool's, as its spec translates them.
	static void nameParameters(ftResult& result, const Json& parameters);

	// The folder a call's paths print relative to, the way the caller named them: its base when that is absolute, else ''.
	static std::string shownBase(const Json& base);
	// An absolute path passes through; a relative one is resolved against an absolute base. The dispatcher fills in the
	// session's folder when a call names no base, so a relative path with no base at all is met only when that folder is
	// unknown. A path wrapped in quotes or brackets is refused, naming the path meant. label is what the refusals call it.
	static std::string resolvedPath(const Json& path, const Json& base, const std::string& label);

	// A path, or a list of them, with a text that lists several ("src, docs", "src docs") taken apart: only
	// where nothing has the whole text as its name and every part exists. Anything else as it came.
	static Json separated(const Json& paths, const Json& base);
};
