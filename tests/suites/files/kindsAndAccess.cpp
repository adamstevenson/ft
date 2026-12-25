// What a file is behind a link, pipes and sockets beside regular files, and why a folder is closed to this user.
#include "files.h"
#include "process.h"
#include "programAnswer.h"
#include "testCase.h"

#include <unistd.h>

namespace {
	void programBehindLink(testCase& test) {
		if(process::find("file").empty()) return;
		const std::string program = builtPrograms::path("ft");
		test.makeLink(program, "link");
		const programAnswer real = test.ft({"stat", program});
		const std::string kind = real.output.substr(std::min(real.output.find("binary: "), real.output.size()));
		if(kind.empty()) test.stop("stat does not call ft a binary: " + real.all());
		test.answers("stat describes the program a link leads to", test.ft({"stat", "link"}), 0, kind.substr(0, 40));
		test.answers("and ft itself behind /proc/self/exe", test.ft({"stat", "/proc/self/exe"}), 0, kind.substr(0, 40));
	}

	void pipesBesideFiles(testCase& test) {
		test.write("mixed/file", "hello\n");
		test.makeLink("file", "mixed/link");
		test.makePipe("mixed/pipe");
		test.answers("du counts a pipe apart from the regular files", test.ft({"du", "mixed"}), 0,
			"6 bytes in 1 regular file, 1 named pipe under mixed/");
		test.answers("find does", test.ft({"find", "mixed"}), 0,
			"1 regular file, 1 named pipe, 1 symlink not counted as files, 6 bytes");
		test.answers("ls does", test.ft({"ls", "mixed"}), 0, "1 regular file, 1 named pipe");
		files::removeFile("mixed/link");
		test.makePipe("mixed/second");
		test.answers("without a link too", test.ft({"find", "mixed"}), 0, "1 regular file, 2 named pipes, 6 bytes");
		test.answers("du as well", test.ft({"du", "mixed"}), 0, "1 regular file, 2 named pipes under mixed/");
	}

	void folderOfAnotherUser(testCase& test) {
		const std::string closed = "/root";
		const auto status = files::linkStatus(closed);
		const bool isClosed = status && S_ISDIR(status->st_mode) && status->st_uid == 0
			&& (status->st_mode & 07777) == 0700;
		if(::geteuid() == 0 || !isClosed) return;
		const std::string reason = "/root/ (mode 0700, owned by root: not entered, not listed)";
		for(const std::string& command : Strings{"du", "find", "ls"}) {
			const programAnswer answer = test.ft({command, closed});
			test.check(command + " gives the owner and mode as the reason",
				text::contains(answer.all(), reason) && !text::contains(answer.all(), "sandbox"), answer.all());
		}
		test.answers("stat does not contradict itself", test.ft({"stat", closed}), 0,
			"entries that cannot be listed (not entered, not listed)");
	}

	const testGroup GROUP("files", {{"a program behind a link", programBehindLink},
		{"pipes beside files", pipesBesideFiles}, {"a closed folder of another user", folderOfAnotherUser}});
}
