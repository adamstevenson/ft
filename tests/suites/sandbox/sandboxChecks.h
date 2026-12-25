#pragma once
#include "mcpClient.h"
#include "sandbox.h"
#include "testCase.h"

#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

// What the files of the sandbox suite share.
namespace sandboxChecks {
	// False where the kernel cannot make a sandbox. The test is then left out, but for a check that ft-mcp refuses to
	// start and says why.
	bool isPossible(testCase& test);

	// A home folder with a secret in it, and a project below it: home/secret, home/project.
	std::string makeProject(testCase& test);

	// A server in the project's sandbox, at that home, with its temporary files in the folder temporary.
	mcpClient serverIn(testCase& test, const Strings& options = {});
	// The arguments of ft_exec for a line of shell in the project.
	Json shellCall(const testCase& test, const std::string& line);

	// Things a process tries inside, each a call that answers below 0 with errno when it is refused.
	class tries {
	public:
		explicit tries(testCase& test, const sandbox::walls& walls) : test(test), walls(walls) {}

		void add(const std::string& name, const std::function<long()>& attempt) { attempts.push_back({name, attempt}); }
		// Does them all in one sandbox.
		void run();
		void allowed(const std::string& name) const;
		// Its answer is one of these errors.
		void refused(const std::string& name, const std::vector<int>& problems) const;

	private:
		testCase& test;
		sandbox::walls walls;
		std::vector<std::pair<std::string, std::function<long()>>> attempts;
		// 0 for one that was done.
		std::map<std::string, int> answers;

		int problemOf(const std::string& name) const;
	};
}
