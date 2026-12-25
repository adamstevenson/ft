// A process of the same user that does not let its descriptors be read.
#include "files.h"
#include "startedProgram.h"
#include "testCase.h"
#include "testEnvironment.h"

#include <fcntl.h>
#include <sys/prctl.h>
#include <unistd.h>

namespace {
	void holderOfOwnUser(testCase& test) {
		if(::geteuid() == 0) return;
		test.write("held", "x");
		const startedProgram holder([]() {
			const int descriptor = ::open("held", O_RDONLY);
			::prctl(PR_SET_DUMPABLE, 0);
			const int ready = ::open("ready", O_WRONLY | O_CREAT, 0600);
			if(descriptor < 0 || ready < 0) return 1;
			::sleep(60);
			return 0;
		});
		if(!waitFor([]() { return files::exists("ready"); })) test.stop("the holder did not start");
		const programAnswer answer = test.ft({"ps", "--holding", "held"});
		test.check("a protected process is not laid to another user",
			answer.exit == 2 && answer.says("protected process") && answer.says("of this user"), answer.all());
		const std::string pid = std::to_string(holder.pid());
		for(const std::string& command : Strings{"env", "limits"}) {
			const programAnswer unread = test.ft({command, "--pid", pid});
			test.check(command + " says that it is protected", unread.all().find("runs as you but is protected") != text::npos,
				unread.all());
		}
	}

	const testGroup GROUP("defects", {{"a holder protected from its own user", holderOfOwnUser}});
}
