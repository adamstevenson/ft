// A filter over several reads, some of which failed.
#include "basedCalls.h"

namespace {
	using basedCalls::callInBase;
	using reply = mcpClient::reply;

	void failuresAmongReads(testCase& test) {
		test.write("a.txt", "one a\nother\n");
		test.write("b.txt", "one b\nother\n");
		const Json names = Json::list({"a.txt", "nosuch.txt", "b.txt"});
		reply run = callInBase("ft_show", {{"files", names}, {"filter", "one|such"}});
		test.check("the lines kept of several files are led by the names of these",
			run.says("\na.txt: 1:one a\n") && run.says("\nb.txt: 1:one b\n"), run.text);
		test.check("the failure of one file does not stand under the name of another",
			run.says("\nfiles[1]: ft: no such file: "), run.text);
		Json reads = Json::list();
		for(const Json& name : names.items()) reads.push(Json::object({{"file", name}}));
		run = callInBase("ft_show", {{"reads", reads}, {"filter", "one|such"}});
		test.check("nor does that of one read", run.says("\nreads[1]: ft: no such file: ")
			&& run.says("\nb.txt: 1:one b\n"), run.text);
	}

	const testGroup GROUP("mcp", {{"a filter over reads that failed", failuresAmongReads}});
}
