// The calls that the notes on repeated calls recommend are calls that work and ask for the same thing.
#include "fakeServers.h"
#include "mcpCalls.h"

namespace {
	using mcpCalls::sessionTexts;
	using mcpCalls::textAt;
	using mcpCalls::toolCall;

	Strings gitTexts(const std::string& repository, const std::string& subcommand) {
		std::vector<toolCall> calls;
		for(const std::string name : {"x", "y", "z"}) {
			const Json arguments = Json::list({subcommand, name});
			calls.push_back({"ft_git", Json::object({{"base", repository}, {"args", arguments}})});
		}
		return sessionTexts(calls);
	}

	void gitCallsOneByOne(testCase& test) {
		const std::string repository = mcpSuite::committedRepository(test, "<?php\n");
		for(const std::string name : {"x", "y", "z"}) test.write(repository + "/" + name, name);
		const std::string added = textAt(gitTexts(repository, "add"), 2);
		test.check("three git add calls are not sent to ft_each, which refuses them",
			!added.empty() && !text::contains(added, "ft_each"), added);
		const std::string listed = textAt(gitTexts(repository, "ls-files"), 2);
		test.check("three git calls that only read are",
			text::contains(listed, R"(ft_each step={"tool":"git","args":["ls-files","{item}"]})"), listed);
	}

	void pageUnderABase(testCase& test) {
		const fakeServer daemon = fakeServer::ofFolder(test.newFolder());
		const toolCall look = {"ft_http", Json::object({{"url", "/"}, {"base_url", daemon.url()}})};
		const std::string second = textAt(sessionTexts({look, look}), 1);
		test.check("a repeated ft_http call with a base_url names the whole url",
			text::contains(second, "ft_wait http=\"" + daemon.url() + "/\" status=200"), second);
	}

	// The ft_wait call that a second such grep of a growing log is told, from its line= on.
	std::string waitAfterGrep(testCase& test, const Json::Object& options) {
		test.write("live.log", "starting\n");
		const Json searched = Json::object({{"files", Json::list({test.pathOf("live.log")})}});
		const toolCall grep = {"ft_grep", searched.with(options)};
		const Json code = Json::list({"-c", "open('live.log', 'a').write('more\\n')"});
		const toolCall append = {"ft_exec",
			Json::object({{"command", "python3"}, {"args", code}, {"base", test.folder()}})};
		const std::string second = textAt(sessionTexts({grep, append, grep}), 2);
		const std::size_t found = second.find("ft_wait line=");
		if(found == text::npos) return second;
		return second.substr(found, second.find(" in=", found) - found);
	}

	void grepOptions(testCase& test) {
		test.same("a literal pattern is quoted for ft_wait",
			waitAfterGrep(test, {{"pattern", "ready ("}, {"fixed", true}}), R"(ft_wait line="ready \\(")");
		test.same("one of any case stays so",
			waitAfterGrep(test, {{"pattern", "ready"}, {"ignore_case", true}}), "ft_wait line=\"(?i)ready\"");
		test.same("the pattern of the lines left out is not waited for",
			waitAfterGrep(test, {{"pattern", "noise"}, {"invert", true}}),
			"ft_wait line=\"<a PCRE for the line you expect>\"");
	}

	const testGroup GROUP("mcp", {{"git calls one by one", gitCallsOneByOne}, {"a page under a base", pageUnderABase},
		{"the options of a repeated grep", grepOptions}});
}
