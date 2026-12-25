#pragma once
#include "mcpClient.h"
#include "testCase.h"

#include <array>
#include <string>
#include <utility>
#include <vector>

// What several files of the server suite share.
namespace serverChecks {
	// For a server at home in the test's folder, with these variables and nothing of whoever runs the tests.
	startOptions atHome(const testCase& test, const std::vector<std::pair<std::string, std::string>>& changes = {});
	// The first line of an answer less its "(0.02s, timeout 5s)".
	std::string verdictOf(const mcpClient::reply& answer);
	// The arguments of ft_exec for a program.
	Json programCall(const std::string& program, const Strings& arguments);

	// Calls that last until somebody stops them, whose programs leave their pid in a file.
	class endlessCalls {
	public:
		explicit endlessCalls(testCase& test);

		// For a server that keeps its temporary files in a folder of their own.
		startOptions options() const;
		Json program() const;
		// An edit of a .php file whose syntax check never ends, so that it waits with the text in a temporary file.
		Json edit() const;
		bool isEditMade() const;

		void forgetLast() const;
		// 0 before a call has started its program.
		pid_t pid() const;
		bool isRunning() const;
		bool comesToRun() const;
		bool comesToEnd() const;
		Strings temporaryFiles() const;

	private:
		const testCase& test;
	};

	// A client that can go away with the server's stdout, which an mcpClient holds as long as it lives.
	class leavingClient {
	public:
		explicit leavingClient(startOptions options);
		leavingClient(const leavingClient&) = delete;
		leavingClient& operator=(const leavingClient&) = delete;
		~leavingClient();

		void ask(const std::string& tool, const Json& arguments) const;
		void hangUp();
		startedProgram& server() { return program; }

	private:
		// Each its end to read and its end to write.
		std::array<int, 2> toServer;
		std::array<int, 2> fromServer;
		startedProgram program;

		startOptions withPipes(startOptions options) const;
	};
}
