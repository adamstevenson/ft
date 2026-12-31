#pragma once
#include "ftResult.h"
#include "json.h"
#include "mcpTool.h"

#include <string>

// The filter every ft tool takes over MCP, like | grep on the end of any call: only the result's lines that match a
// PCRE are kept. The first line, the verdict or summary, always stays, so totals are never lost, and one closing line
// says how many lines the filter kept; when it kept none, the first lines it sifted follow, to fit the pattern to. The
// dispatcher applies it to a tool's reply and a step to its output; no tool sees the parameter.
class outputFilter {
public:
	static constexpr const char* PARAMETER = "filter";

	// Whether a tool takes the filter: not an editor, and no parameter or other name of its own is filter.
	static bool appliesTo(const mcpTool& tool);
	// The inputSchema tools/list serves for a tool: its own, with the output filter where it applies.
	static Json servedSchema(const mcpTool& tool);
	// Whether a step's filter is the output filter: given, and not a parameter of the tool's own.
	static bool isGiven(const Json& step, const mcpTool& tool);

	// '' when the filter can run, else the sentence that refuses the call before its tool runs.
	static std::string refusal(const Json& pattern);
	// A result's reply with only its first line and the lines matching the pattern, as many as one reply holds, then the
	// count. When it kept none, the count says the first line is no count of what the filter asked for. A filter written
	// to pick files names the one of the tool's parameters that does. The notes that tell of something missing follow the
	// count, whether they match or not, as a line the filter never read would else pass for one that is not there.
	static std::string replyOf(const ftResult& result, const std::string& pattern, const Json& parameters);
	// A step's result with its body, data, files and folders narrowed alike, so the next step reads what is shown. A
	// step's verdict, its first line, is held apart from its body and is never filtered. A path goes when the filter
	// dropped every line that named it, relative to base or whole; one that no line named, such as the one file a read
	// is of, stays.
	static ftResult appliedToResult(const ftResult& given, const std::string& pattern, const std::string& base);
	// Whether a note, of a result or of a step or file it names, tells of rows or bytes that are not in the result:
	// "89 more; limit=94 shows them all", "steps[0] (grep): capped at 5 matches; ...", what replyBudget and cappedRun cut.
	static bool tellsOfMissing(const std::string& note);
};
