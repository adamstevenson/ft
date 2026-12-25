#pragma once
#include "mcpSuite.h"

#include <initializer_list>
#include <string>
#include <vector>

// Calls on a test's files, and several calls in one session.
namespace mcpCalls {
	// {"tool":"grep", ...}, a step of ft_pipe, ft_each or ft_retry.
	Json step(const std::string& tool, const Json::Object& fields = {});
	// An ft_tally step that counts what the pattern takes from the text of the step before it.
	Json tallyOf(const std::string& pattern);

	// Whether a line of ft_stats gives this value, "sum  60", or one of ft_tally this count, "  2  x".
	bool hasStatistic(const std::string& text, const std::string& name, long long value);
	bool hasTally(const std::string& text, long long count, const std::string& value);

	std::string firstLineOf(const mcpClient::reply& reply);

	struct toolCall {
		std::string tool;
		Json arguments;
	};
	// The text of each reply of one session, in this folder or the current one, that makes these calls in turn.
	Strings sessionTexts(const std::vector<toolCall>& calls, const std::string& folder = "");
	// '' for a reply that did not come.
	std::string textAt(const Strings& texts, std::size_t index);
	// The texts as JSON, for the detail of a check.
	std::string shown(const Strings& texts);

	// The server runs in the folder above the test's own, so what it is to find there it finds by its base alone.
	class basedTools {
	public:
		explicit basedTools(const testCase& test);

		const std::string& base() const { return baseFolder; }
		// A call in a server of its own, with the base among its arguments unless they give another.
		mcpClient::reply call(const std::string& tool, const Json::Object& arguments) const;
		mcpClient::reply pipe(std::initializer_list<Json> steps) const;
		// For a server that takes several calls from that folder.
		startOptions options() const;

	private:
		std::string baseFolder;
		std::string folderAbove;
	};
}
