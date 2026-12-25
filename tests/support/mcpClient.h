#pragma once
#include "json.h"
#include "startedProgram.h"

#include <optional>
#include <string>
#include <utility>

// One ft-mcp of a test's own, spoken to over its pipes, a call at a time.
class mcpClient {
public:
	// Without options it runs in the current folder with the test's environment.
	explicit mcpClient(startOptions options = {});
	mcpClient(const Strings& command, startOptions options);

	// What a tool answered.
	struct reply {
		std::string text;
		bool isError = true;

		bool says(std::string_view words) const { return text::contains(text, words); }
		// Below its verdict, the first line.
		std::string rows() const;
	};
	// A call in a server of its own, so that no call before it adds advice to the answer.
	static reply callAlone(const std::string& tool, const Json& arguments, const startOptions& options = {});

	// A call sent, and the answer to the call sent first of those not answered yet.
	void ask(const std::string& tool, const Json& arguments);
	reply answer();
	reply call(const std::string& tool, const Json& arguments);
	// With the seconds it took.
	std::pair<reply, double> timed(const std::string& tool, const Json& arguments);
	// With the seconds of a processor it took, which other work on the machine hardly changes.
	std::pair<reply, double> measured(const std::string& tool, const Json& arguments);
	// What the server and the programs it ran to their end took so far.
	double processorSeconds() const;
	// Python code run by ft_exec with this timeout.
	std::pair<reply, double> python(const std::string& code, int timeout);
	// The notes of a call's answer that hold these words, without the word note.
	Strings notesOf(const std::string& tool, const Json& arguments, std::string_view words);

	// A request with the next id; its reply is the whole message, null when none comes in time.
	Json request(const std::string& method, const Json& params);
	Json nextReply(double seconds = 60);
	// A line sent as it stands, and the reply to it.
	void write(const std::string& line);
	Json exchange(const std::string& line);
	// Takes back the call asked last, or one so many calls before it.
	void cancel(int before = 0);
	Strings toolNames();

	startedProgram& server() { return program; }
	pid_t pid() const { return program.pid(); }

	// "{"jsonrpc":"2.0","id":...}" for a request.
	static std::string line(const Json& id, const std::string& method, const Json& params = Json::object());

private:
	startedProgram program;
	int lastId = 0;

	static startOptions spokenTo(startOptions options);
	static reply replyOf(const Json& message);
};
