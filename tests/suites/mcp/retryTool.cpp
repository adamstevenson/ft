// ft_retry: a step again until it works, and what it says of the attempts that failed.
#include "mcpCalls.h"
#include "regex.h"
#include "wallClock.h"

namespace {
	using mcpCalls::basedTools;
	using mcpCalls::sessionTexts;
	using mcpCalls::step;
	using mcpCalls::textAt;

	const Json FLAKY = step("run", {{"file", "flaky.php"}});
	const Json BUSY = step("run", {{"file", "busy.php"}});

	// Fails until its third run, and prints which run it is.
	void writeFlaky(testCase& test) {
		test.write("flaky.php", "<?php\n$count = (int)@file_get_contents(__DIR__ . '/count') + 1;\n"
			"file_put_contents(__DIR__ . '/count', $count);\necho \"count $count\\n\";\nif($count < 3) exit(1);\n");
	}

	// Says the same on its first three runs, another thing on the fourth, and works on the fifth.
	void writeBusy(testCase& test) {
		test.write("busy.php", "<?php\n$count = (int)@file_get_contents(__DIR__ . '/busyCount') + 1;\n"
			"file_put_contents(__DIR__ . '/busyCount', $count);\nif($count === 5) exit(\"ready\\n\");\n$said = 'no slot free';\n"
			"if($count === 4) $said = 'slot freed, starting';\necho \"$said\\nholder pid 7\\n\";\nexit(75);\n");
	}

	void untilItWorks(testCase& test) {
		if(process::find("php").empty()) return;
		writeFlaky(test);
		const mcpClient::reply run = basedTools(test).call("ft_retry", {{"interval", 0.1}, {"step", FLAKY}});
		test.check("ft_retry runs until the step succeeds", !run.isError
			&& regex::matches("~^succeeded on attempt 3 after \\d+\\.\\ds~", run.text) && run.says("count 3"), run.text);
	}

	void untilAPattern(testCase& test) {
		if(process::find("php").empty()) return;
		writeFlaky(test);
		const basedTools tools(test);
		mcpClient::reply run = tools.call("ft_retry", {{"interval", 0.1}, {"until_pattern", "count 2"}, {"step", FLAKY}});
		test.check("ft_retry until_pattern stops at the first matching output",
			text::startsWith(run.text, "succeeded on attempt 2"), run.text);
		run = tools.call("ft_retry", {{"until_pattern", "("}, {"step", FLAKY}});
		test.check("ft_retry refuses a broken until_pattern", run.isError && run.says("until_pattern"), run.text);
	}

	// PCRE gives up on such a pattern, which says nothing of whether it matches.
	void patternOfTooManySteps(testCase& test) {
		test.write("long.txt", text::repeat("a", 60) + "!\n");
		const double started = wallClock::preciseNow();
		const mcpClient::reply run = basedTools(test).call("ft_retry", {{"interval", 0.1}, {"timeout", 20},
			{"until_pattern", "(a+)+$"}, {"step", step("show", {{"file", "long.txt"}})}});
		test.check("ft_retry says that until_pattern takes too many steps, and does not try again", run.isError
			&& run.says("too much backtracking") && wallClock::preciseNow() - started < 10, run.text);
	}

	void stepWithAWrongValue(testCase& test) {
		const double started = wallClock::preciseNow();
		const mcpClient::reply run = basedTools(test).call("ft_retry", {{"timeout", 20},
			{"step", step("ls", {{"paths", "."}, {"limit", "many"}})}});
		test.check("a step that can never work is refused at once", run.isError
			&& wallClock::preciseNow() - started < 10
			&& run.says("step: limit is a number, not \"many\", so nothing ran"), run.text);
	}

	// A program that is not there yet may come, one ft_exec does not run never will.
	void stepThatIsRefused(testCase& test) {
		const basedTools tools(test);
		const Strings refused = {"sudo id", "no-such-program", "cat a.txt", "php -v", "curl -o a http://127.0.0.1/"};
		for(const std::string& program : refused) {
			const mcpClient::reply run = tools.call("ft_retry", {{"interval", 0.1}, {"timeout", 2},
				{"step", step("exec", {{"command", program}})}});
			test.check("ft_retry does not try " + program, run.isError && text::startsWith(run.text, "step: ft_exec")
				&& run.says(", so nothing ran"), run.text);
		}
		const mcpClient::reply absent = tools.call("ft_retry", {{"interval", 0.1}, {"attempts", 2},
			{"step", step("exec", {{"command", "./later/node"}})}});
		test.check("ft_retry tries a program that is not there yet",
			text::startsWith(absent.text, "gave up after 2 attempts"), absent.text);
	}

	void afterItsAttempts(testCase& test) {
		if(process::find("php").empty()) return;
		writeFlaky(test);
		const mcpClient::reply run = basedTools(test).call("ft_retry", {{"interval", 0.1}, {"attempts", 2}, {"step", FLAKY}});
		test.check("ft_retry gives up after its attempts with the last error", !run.isError
			&& regex::matches("~^gave up after 2 attempts \\(\\d+\\.\\ds\\): exit 1: count 2~", run.text), run.text);
	}

	void afterItsTime(testCase& test) {
		test.write("src/a.txt", "needle here\n");
		const double started = wallClock::preciseNow();
		const mcpClient::reply run = basedTools(test).call("ft_retry", {{"interval", 0.2}, {"timeout", 1},
			{"step", step("grep", {{"pattern", "absent"}, {"files", Json::list({"src/a.txt"})}})}});
		const double took = wallClock::preciseNow() - started;
		test.check("ft_retry gives up when its time runs out",
			text::startsWith(run.text, "gave up after") && run.says("no match for absent") && took < 20, run.text);
	}

	void retryInPipe(testCase& test) {
		if(process::find("php").empty()) return;
		writeFlaky(test);
		const mcpClient::reply run = basedTools(test).pipe({step("retry", {{"interval", 0.1}, {"step", FLAKY}}),
			step("stats", {{"pipe", "text"}, {"pattern", "count (\\d+)"}})});
		test.check("ft_retry in ft_pipe hands on the output of its last attempt",
			run.says("succeeded on attempt 3") && regex::matches("~\\b3\\b~", run.text) && !run.says("count 1"), run.text);
	}

	void failedAttemptsBeforeSuccess(testCase& test) {
		if(process::find("php").empty()) return;
		writeBusy(test);
		const mcpClient::reply run = basedTools(test).call("ft_retry", {{"interval", 0.1}, {"step", BUSY}});
		test.check("ft_retry says what each failed attempt said, folding those that said the same",
			text::startsWith(run.text, "succeeded on attempt 5 after ")
			&& run.says("\nattempts 1-3: exit 75: no slot free\n  holder pid 7\nattempt 4: exit 75: slot freed, starting\n"
				"  holder pid 7\nthe last attempt's output:\nready"), run.text);
	}

	void failedAttemptsBeforeGivingUp(testCase& test) {
		if(process::find("php").empty()) return;
		writeBusy(test);
		const mcpClient::reply run = basedTools(test).call("ft_retry", {{"interval", 0.1}, {"attempts", 3}, {"step", BUSY}});
		test.check("ft_retry that gives up says what the attempts before the last said too",
			regex::matches("~^gave up after 3 attempts .*: exit 75: no slot free$~m", run.text)
			&& run.says("attempts 1-2: exit 75: no slot free"), run.text);
	}

	// Models that a note sent to ft_retry after a failed run left that run out of their count of attempts.
	void noAdviceToRetry(testCase& test) {
		if(process::find("php").empty()) return;
		writeBusy(test);
		const mcpCalls::toolCall busyRun = {"ft_run", Json::object({{"file", "busy.php"}})};
		const Strings texts = sessionTexts({busyRun, busyRun}, test.folder());
		test.check("a run that fails, once or again, is answered with no advice to retry it", texts.size() == 2
			&& text::startsWith(textAt(texts, 0), "exit 75") && text::startsWith(textAt(texts, 1), "exit 75")
			&& !text::contains(text::join("", texts), "ft_retry"), mcpCalls::shown(texts));
	}

	void stepAsAList(testCase& test) {
		test.write("abc.txt", "abc");
		const mcpClient::reply run = basedTools(test).call("ft_retry",
			{{"step", Json::list({step("stat", {{"paths", Json::list({"abc.txt"})}})})}});
		test.check("ft_retry takes its step as a list of one",
			!run.isError && text::startsWith(run.text, "succeeded on attempt 1"), run.text);
	}

	const testGroup GROUP("mcp", {{"ft_retry until the step works", untilItWorks},
		{"ft_retry until a pattern", untilAPattern},
		{"ft_retry until a pattern of too many steps", patternOfTooManySteps},
		{"ft_retry of a step with a wrong value", stepWithAWrongValue},
		{"ft_retry of a refused program", stepThatIsRefused},
		{"ft_retry after its attempts", afterItsAttempts}, {"ft_retry after its time", afterItsTime},
		{"ft_retry in a pipe", retryInPipe}, {"failed attempts before a success", failedAttemptsBeforeSuccess},
		{"failed attempts before giving up", failedAttemptsBeforeGivingUp}, {"no advice to retry", noAdviceToRetry},
		{"a step as a list of one", stepAsAList}});
}
