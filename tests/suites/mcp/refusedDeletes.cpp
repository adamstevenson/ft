// An edit of a refused batch whose text another tool has taken out since is made, and is not missed.
#include "mcpCalls.h"

namespace {
	using mcpCalls::textAt;

	Json deleting(const std::string& anchor) {
		return Json::object({{"op", "delete"}, {"anchor", anchor}});
	}

	Json portFrom(const std::string& anchor) {
		return Json::object({{"op", "replace"}, {"anchor", anchor}, {"with", "port 90"}});
	}

	mcpCalls::toolCall batchOf(const Json& edits) {
		return {"ft_batch", Json::object({{"r.txt", edits}})};
	}

	// The reply to a batch sent after a refused one with this deletion, and after ft_replace took the line out.
	std::string replyAfter(testCase& test, const Json& deletion) {
		const std::string folder = test.newFolder();
		test.write(folder + "/r.txt", "keep\nDEBUG drop me\nport 80\nend\n");
		const mcpCalls::toolCall taking = {"ft_replace",
			Json::object({{"files", Json::list({"r.txt"})}, {"search", "DEBUG drop me\n"}, {"replacement", ""}})};
		return textAt(mcpCalls::sessionTexts({batchOf(Json::list({deletion, portFrom("port 81")})), taking,
			batchOf(Json::list({portFrom("port 80")}))}, folder), 2);
	}

	void madeElsewhere(testCase& test) {
		std::string text = replyAfter(test, deleting("DEBUG drop me\n"));
		test.check("a deletion that ft_replace made is not called left out",
			text::startsWith(text, "{\"status\":\"success\""), text);
		text = replyAfter(test, deleting("DEBUG drop it"));
		test.check("one whose text was never in the file still is",
			text::contains(text, "left out 1 edit of it that the file still lacks, at 'DEBUG drop it'"), text);
	}

	const testGroup GROUP("mcp", {{"a refused deletion made by another tool", madeElsewhere}});
}
