// Programs that are run, and what ft makes of the signals and streams it was started with itself.
#include "fail.h"
#include "files.h"
#include "mcpClient.h"
#include "process.h"
#include "testCase.h"
#include "wallClock.h"

#include <csignal>
#include <fcntl.h>
#include <sys/resource.h>
#include <unistd.h>

namespace {
	std::string quotedFt() {
		return text::shellQuoted(builtPrograms::path("ft"));
	}

	// A daemon or a script may have set this, and exec passes it on.
	startedProgram startedIgnoringEnds(const Strings& command) {
		std::signal(SIGCHLD, SIG_IGN);
		startedProgram program(command, {.isSpokenTo = true});
		std::signal(SIGCHLD, SIG_DFL);
		return program;
	}

	void endsNobodyWaitsFor(testCase& test) {
		startedProgram ft = startedIgnoringEnds({builtPrograms::path("ft"), "test", "sh", "-c", "exit 3"});
		const std::string said = ft.rest();
		test.check("an ft that inherits an ignored SIGCHLD sees a failure", text::startsWith(said, "exit 3 "), said);
		test.same("and does not pass it off as a success", ft.ending().exit, FT_NO_MATCH);

		std::signal(SIGCHLD, SIG_IGN);
		const process::result unknown = process::run({.command = {"true"}});
		std::signal(SIGCHLD, SIG_DFL);
		test.same("an exit code the system does not tell is none", unknown.exit, -1);
	}

	void missingStreams(testCase& test) {
		const std::string failing = quotedFt() + " test sh -c 'echo \"FAIL one\" >&2; echo said; exit 1'";
		for(const char* closed : {"2>&-", "<&-", "<&- 2>&-"}) {
			const programAnswer answer = programAnswer::ofShell(failing + " " + closed);
			test.check(std::string("all a program writes is there with ") + closed,
				answer.says("FAIL one") && answer.says("said"), answer.all());
		}
		test.answers("no stdout is said on stderr", programAnswer::ofShell(quotedFt() + " help >&-"), FT_ERROR,
			"ft: cannot write the output: Bad file descriptor");
		test.answers("no stdin is no empty text", programAnswer::ofShell(quotedFt() + " json --stdin <&-"), FT_ERROR,
			"ft: cannot read stdin: Bad file descriptor");
	}

	void inputThatIsNone(testCase& test) {
		test.write("t.csv", "id,name\n1,a\n2,b\n");
		test.write("empty.txt", "");
		for(const char* arguments : {"table --where t.csv", "diff --stdin empty.txt", "json --stdin"}) {
			test.answers(std::string("a folder as the stdin of ft ") + arguments + " is an error",
				programAnswer::ofShell(quotedFt() + " " + arguments + " < ."), FT_ERROR,
				"cannot read stdin: Is a directory");
		}
	}

	void outputNobodyKeeps(testCase& test) {
		if(::access("/dev/full", W_OK) != 0) return;
		test.write("long.txt", text::repeat("a line of text\n", 20000));
		for(const char* arguments : {"help", "show long.txt", "ls ."}) {
			test.answers(std::string("ft ") + arguments + " says that the disk is full",
				programAnswer::ofShell(quotedFt() + " " + arguments + " > /dev/full"), FT_ERROR,
				"ft: cannot write the output: No space left on device");
		}
		for(const char* program : {"ft-hook", "leanft"}) {
			test.answers(std::string(program) + " says so too",
				programAnswer::ofShell(text::shellQuoted(builtPrograms::path(program)) + " help > /dev/full"), FT_ERROR,
				std::string(program) + ": cannot write the output: No space left on device");
		}
	}

	void readerThatWentAway(testCase& test) {
		int ends[2];
		if(::pipe(ends) != 0) test.stop("no pipe");
		::close(ends[0]);
		startedProgram help({builtPrograms::path("ft"), "help"}, {.keepsErrors = true, .descriptors = {{1, ends[1]}}});
		::close(ends[1]);
		const int exit = help.ending().exit;
		test.same("a reader that went away is no failure", exit, FT_OK);
		test.same("and nothing is said of it", help.errors(), "");
	}

	void lockedFolder(testCase& test) {
		if(::geteuid() == 0) return;
		test.makeFolder("locked", 0);
		const std::string folder = test.pathOf("locked");
		test.check("nothing is started in a folder that may not be entered",
			!process::run({.command = {"true"}, .folder = folder}).started);
		const std::string reason = "cannot enter " + folder + ": Permission denied";
		test.same("the reason names the folder", files::lastProblem(), reason);
		const mcpClient::reply run = mcpClient::callAlone("ft_exec",
			Json::object({{"base", folder}, {"command", "sort --version"}}));
		test.check("ft_exec gives that reason", run.isError && run.says(reason), run.text);
	}

	// A pipe holds more than 64 KB where the pages of memory are large, and where a program asked for it.
	void fullPipe(testCase& test) {
		if(process::find("python3").empty()) return;
		constexpr std::size_t WRITTEN = 1000000;
		std::size_t taken = 0;
		process::run({.command = {"python3", "-c", "import fcntl, os\nfcntl.fcntl(1, 1031, 1 << 20)\n"
			"os.write(1, b'x' * " + std::to_string(WRITTEN) + ")"},
			.takeOutput = [&](std::string_view bytes) {
				// The program ends meanwhile, with most of what it wrote still in the pipe.
				if(taken == 0) wallClock::sleep(0.2);
				taken += bytes.size();
			}});
		test.same("all that a program left in its pipe is taken", taken, WRITTEN);
	}

	long long openDescriptors() {
		constexpr int MOST = 256;
		long long open = 0;
		for(int descriptor = 0; descriptor < MOST; descriptor++) open += ::fcntl(descriptor, F_GETFD) >= 0;
		return open;
	}

	void runWithoutDescriptors(testCase& test) {
		const int lowestFree = ::dup(STDIN_FILENO);
		::close(lowestFree);
		struct rlimit before = {};
		::getrlimit(RLIMIT_NOFILE, &before);
		// Room for one pipe of the three.
		const struct rlimit few = {static_cast<rlim_t>(lowestFree) + 3, before.rlim_max};
		const long long openBefore = openDescriptors();
		::setrlimit(RLIMIT_NOFILE, &few);
		const process::result ran = process::run({.command = {"/bin/sh", "-c", "true"}});
		const std::string reason = files::lastProblem();
		::setrlimit(RLIMIT_NOFILE, &before);
		test.check("a program without its pipes is not started", !ran.started);
		test.same("for this reason", reason, "Too many open files");
		test.same("and no pipe stays open", openDescriptors(), openBefore);
	}

	const testGroup GROUP("support", {{"ends nobody waits for", endsNobodyWaitsFor},
		{"missing streams", missingStreams}, {"input that is none", inputThatIsNone}, {"output nobody keeps", outputNobodyKeeps},
		{"a reader that went away", readerThatWentAway}, {"a locked folder", lockedFolder}, {"a full pipe", fullPipe},
		{"a run without descriptors", runWithoutDescriptors}});
}
