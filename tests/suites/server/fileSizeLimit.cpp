// A limit on the size of files: a write past it fails with its reason and ends neither ft nor the server.
#include "files.h"
#include "regex.h"
#include "serverChecks.h"

#include <charconv>
#include <csignal>

namespace {
	const std::string LIMITED = "ulimit -f 20; exec \"$0\" \"$@\"";
	const std::string LARGE = text::repeat("0123456789\n", 40000);

	void commands(testCase& test) {
		test.makeFolder("folder");
		const programAnswer written = programAnswer::of(
			{"bash", "-c", LIMITED, builtPrograms::path("ft"), "write", "folder/large.txt"}, {.input = LARGE});
		test.answers("a file that is too large is refused with the reason", written, 1, "File too large");
		test.same("and leaves nothing", files::names("folder").value_or(Strings{"?"}), Strings{});
	}

	void serverCalls(testCase& test) {
		mcpClient server({"bash", "-c", LIMITED, builtPrograms::path("ft-mcp")}, serverChecks::atHome(test));
		const mcpClient::reply refused = server.call("ft_exec", Json::object({{"command", "sort"}, {"stdin", LARGE}}));
		test.check("a server answers a call whose stdin is too large", refused.says("File too large"), refused.text);
		const mcpClient::reply next = server.call("ft_exec", serverChecks::programCall("sort", {"/proc/self/status"}));
		const std::string shown = regex::first("~SigIgn:\\s*(\\w+)~", next.text).value_or(regex::match{})[1];
		unsigned long long ignored = 0;
		const bool isRead = std::from_chars(shown.data(), shown.data() + shown.size(), ignored, 16).ec == std::errc();
		test.check("and the programs it starts have the signal as usual",
			isRead && (ignored & 1ULL << (SIGXFSZ - 1)) == 0, next.text);
	}

	const testGroup GROUP("server", {{"ft under a file size limit", commands},
		{"a server under a file size limit", serverCalls}});
}
