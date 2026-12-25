#include "sandboxChecks.h"

#include "fail.h"
#include "process.h"
#include "testEnvironment.h"

#include <algorithm>
#include <cerrno>
#include <cstring>

namespace {
	constexpr int NOT_TRIED = -1;
	const std::string END = "end";
}

bool sandboxChecks::isPossible(testCase& test) {
	const std::string lacking = sandbox::missing();
	if(lacking.empty()) return true;
	const programAnswer refusal = programAnswer::of({builtPrograms::path("ft-mcp"), "--sandbox", makeProject(test)});
	test.check("without the kernel's support the server does not start and says why",
		refusal.exit == 1 && refusal.complains(lacking), refusal.all());
	return false;
}

std::string sandboxChecks::makeProject(testCase& test) {
	test.write("home/secret", "a secret\n");
	test.makeFolder("home/project");
	testEnvironment::set("HOME", test.pathOf("home"));
	return test.pathOf("home/project");
}

mcpClient sandboxChecks::serverIn(testCase& test, const Strings& options) {
	Strings command = {builtPrograms::path("ft-mcp"), "--sandbox", makeProject(test)};
	command.insert(command.end(), options.begin(), options.end());
	test.makeFolder("temporary");
	const Strings environment = testEnvironment::with({{"TMPDIR", test.pathOf("temporary")}});
	return mcpClient(command, {.environment = environment, .isSpokenTo = true});
}

Json sandboxChecks::shellCall(const testCase& test, const std::string& line) {
	// ft_exec has no shell in its list, and python3 is one of its programs.
	const std::string starter = "import subprocess, sys; sys.exit(subprocess.call(sys.argv[1], shell=True))";
	return Json::object({{"command", "python3"}, {"args", Strings{"-c", starter, line}},
		{"base", test.pathOf("home/project")}});
}

void sandboxChecks::tries::run() {
	const auto tryAll = [&](const std::string& temporaryFolder) {
		sandbox::confine(walls, temporaryFolder);
		for(const auto& [name, attempt] : attempts) {
			errno = 0;
			int problem = 0;
			if(attempt() < 0) problem = errno;
			console::out(std::to_string(problem) + " " + name + "\n");
		}
		console::out(END + "\n");
		return FT_OK;
	};
	startedProgram inside([&]() { return sandbox::supervise(tryAll); }, {.isSpokenTo = true, .keepsErrors = true});
	bool isWhole = false;
	while(const std::optional<std::string> line = inside.line()) {
		const Strings parts = text::split(" ", *line, 2);
		if(parts.size() == 2) answers[parts[1]] = static_cast<int>(text::toInteger(parts[0]));
		isWhole = *line == END;
	}
	test.check("every try was made", isWhole, inside.errors());
}

int sandboxChecks::tries::problemOf(const std::string& name) const {
	const auto found = answers.find(name);
	if(found == answers.end()) return NOT_TRIED;
	return found->second;
}

void sandboxChecks::tries::allowed(const std::string& name) const {
	const int problem = problemOf(name);
	test.check(name + " is allowed", problem == 0, std::strerror(problem));
}

void sandboxChecks::tries::refused(const std::string& name, const std::vector<int>& problems) const {
	const int problem = problemOf(name);
	const bool isExpected = std::find(problems.begin(), problems.end(), problem) != problems.end();
	test.check(name + " is refused", isExpected, std::strerror(problem));
}
