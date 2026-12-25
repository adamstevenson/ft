// Each command is in the help, and its tool costs a caller few bytes: the description plus the compact inputSchema.
#include "testCase.h"

namespace {
	constexpr std::size_t MOST_BYTES = 900;

	Json toolOf(const testCase& test, const std::string& command) {
		return test.ft({"schema", command}).json();
	}

	void checkHelp(testCase& test, const std::string& command) {
		const programAnswer help = test.ft({"help", command});
		test.check(command + " is documented in help", help.exit == 0
			&& text::startsWith(help.output, "usage: ft " + command), help.all());
	}

	void checkSize(testCase& test, const std::string& command, std::size_t most = MOST_BYTES) {
		const Json tool = toolOf(test, command);
		const std::size_t served = tool["description"].text().size() + tool["inputSchema"].plain().size();
		test.check("the " + command + " tool description and schema stay within " + std::to_string(most) + " bytes",
			tool["description"].truthy() && served <= most, std::to_string(served) + " bytes");
	}

	void checkRecords(testCase& test, const std::string& command) {
		const Json tool = toolOf(test, command);
		test.check(command + " answers in records", tool["records"].truthy(), tool.plain());
	}

	void moving(testCase& test) {
		for(const std::string& command : Strings{"mkdir", "mv", "cp"}) {
			checkHelp(test, command);
			checkSize(test, command);
		}
	}

	void reading(testCase& test) {
		for(const std::string& command : Strings{"test", "git_status", "tail", "json", "table", "diff", "limits", "env",
			"mem", "service", "cron", "sys", "whoami"}) {
			checkHelp(test, command);
			checkSize(test, command);
			checkRecords(test, command);
		}
	}

	void files(testCase& test) {
		for(const std::string& command : Strings{"du", "df", "stat", "chmod", "link"}) {
			checkHelp(test, command);
			checkSize(test, command);
		}
		// These two carry the shared file selection (name, iname, size, type, exclude, all) on purpose, so a file set
		// described to ft_find is described to them in one call.
		checkHelp(test, "find");
		checkSize(test, "find", 960);
		checkHelp(test, "hash");
		checkSize(test, "hash", 980);
	}

	void contents(testCase& test) {
		for(const std::string& command : Strings{"archive", "tmp", "snapshot", "encoding", "decode", "secrets"}) {
			checkHelp(test, command);
			checkSize(test, command);
			checkRecords(test, command);
		}
	}

	void network(testCase& test) {
		for(const std::string& command : Strings{"dns", "tls", "reach"}) {
			checkHelp(test, command);
			checkSize(test, command);
		}
		checkSize(test, "http", 1500);
	}

	const testGroup GROUP("unit", {{"help of mkdir, mv and cp", moving}, {"help of commands that read", reading},
		{"help of file commands", files}, {"help of archive, scratch and text tools", contents},
		{"help of network tools", network}});
}
