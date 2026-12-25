// What the server tells every session in its instructions. ft_pipe's description lists every tool, so they point there
// in place of naming a set of tools per kind of task; they still ask for independent calls in one turn.
#include "encoding.h"
#include "mcpCalls.h"
#include "regex.h"

namespace {
	void instructions(testCase& test) {
		std::map<long long, Json> replies = mcpSuite::converse({{"tools/list"}});
		const std::string words = replies[0]["result"]["instructions"].text();
		const auto say = [&words](std::string_view part) { return text::contains(words, part); };
		test.check("the instructions say ft_pipe's description lists every tool's parameters",
			say("ft_pipe's description lists every tool's parameters"), words);
		test.check("the instructions carry no per-kind tool lists",
			!words.empty() && !regex::matches("~\\b(Files|Network|Processes|Edits|Also): ft_~", words), words);
		test.check("the instructions ask for independent calls in one turn", say("same turn"), words);
		test.check("the instructions name ft_ps, not the retired ft_open, for open and deleted files",
			!say("ft_open") && say("ft_ps holding=") && say("deleted=true"), words);
		const std::size_t characters = encoding::length(words);
		test.check("the instructions fit the 2048 characters Claude Code keeps",
			characters < 2048, std::to_string(characters) + " characters");
		test.check("the instructions define the shared parameters once",
			say("Shared parameters mean the same in every tool: base is")
			&& say("paths and files are interchangeable") && say("filter is a PCRE"), words);
		test.check("the instructions send dependent steps through ft_pipe, always loaded",
			say("ft_batch, ft_pipe. Read the task")
			&& say("piped lines fill the next tool's list (urls, targets, paths)"), words);
		test.check("the instructions put independent questions in one ft_pipe call, with no ToolSearch",
			say("ask independent questions in ONE ft_pipe call, a step each: a step names any ft tool but the editors, rm"
				" and rs, loaded or not, with no ToolSearch") && say("Load a tool only to call it directly"), words);
	}

	const testGroup GROUP("mcp", {{"the instructions", instructions}});
}
