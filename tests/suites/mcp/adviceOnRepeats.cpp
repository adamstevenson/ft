// What a session's repeated calls are told: a loop by hand is sent to ft_each, polling to ft_wait, and an advice is
// given once.
#include "fakeServers.h"
#include "mcpCalls.h"
#include "regex.h"
#include "wallClock.h"

#include <fcntl.h>
#include <unistd.h>

namespace {
	using mcpCalls::sessionTexts;
	using mcpCalls::shown;
	using mcpCalls::step;
	using mcpCalls::textAt;
	using mcpCalls::toolCall;

	const std::string EACH_TOOL = "ft_each";
	const std::string WAIT_TOOL = "ft_wait";
	const std::string WAIT_FOR_LINE = "ft_wait line=";
	const std::string BEING_WRITTEN = "may still be written";

	void writeStems(testCase& test) {
		for(const std::string stem : {"a", "b", "c", "d", "e"}) test.write(stem + ".txt", stem + "\n");
	}

	toolCall checksumOf(const std::string& path) {
		return {"ft_exec", Json::object({{"command", "sha256sum"}, {"args", Json::list({"--tag", path})}})};
	}

	// Calls that differ only in the file they hash: the third reply names the ft_each call that hashes them all, the glob
	// standing for the files.
	void threeAlikeCalls(testCase& test) {
		const std::string folder = test.folder();
		std::vector<toolCall> calls;
		for(const std::string stem : {"a", "b", "c"}) {
			test.write(stem + ".txt", stem + "\n");
			calls.push_back(checksumOf(folder + "/" + stem + ".txt"));
			calls.back().arguments["base"] = folder;
		}
		const Strings texts = sessionTexts(calls, folder);
		test.check("the first two alike calls carry no loop note",
			texts.size() == 3 && !text::contains(textAt(texts, 0) + textAt(texts, 1), EACH_TOOL), shown(texts));
		const std::string third = textAt(texts, 2);
		test.check("the third alike call names the ft_each call that runs them all",
			text::contains(third, "note: 3 ft_exec calls in a row differ only in args[1]") && text::contains(third,
				R"(ft_each step={"tool":"exec","command":"sha256sum","args":["--tag","{item}"]} files=[")"
				+ folder + "/*.txt\"]"), third);
	}

	void loopsApart(testCase& test) {
		writeStems(test);
		std::vector<toolCall> calls;
		for(const std::string stem : {"a", "b", "c", "d", "e"}) calls.push_back(checksumOf(test.pathOf(stem + ".txt")));
		calls.push_back({"ft_ls", Json::object({{"paths", Json::list({"."})}})});
		for(const std::string stem : {"a", "b", "c"}) calls.push_back(checksumOf(test.pathOf(stem + ".txt")));
		const Strings texts = sessionTexts(calls, test.folder());
		test.check("a run of alike calls gets the loop note once, and a later run again", texts.size() == 9
			&& text::contains(textAt(texts, 2), EACH_TOOL) && !text::contains(textAt(texts, 3) + textAt(texts, 4), EACH_TOOL)
			&& text::contains(textAt(texts, 8), EACH_TOOL), shown(texts));
	}

	void descriptionOfExec(testCase& test) {
		std::map<long long, Json> replies = mcpSuite::converse({{"tools/list"}});
		std::string description;
		for(const Json& tool : replies[1]["result"]["tools"].items()) {
			if(tool["name"].text() == "ft_exec") description = tool["description"].text();
		}
		test.check("ft_exec's description sends a command over many files to ft_each",
			text::contains(description, "The same command over many files or items: ft_each"), description);
	}

	// A tool with a list form of the varying parameter (file beside files) is pointed at that, not at ft_each.
	void readsOneByOne(testCase& test) {
		writeStems(test);
		std::vector<toolCall> calls;
		for(const std::string stem : {"a", "b", "c"}) {
			calls.push_back({"ft_show", Json::object({{"file", stem + ".txt"}, {"base", test.folder()}})});
		}
		const std::string last = textAt(sessionTexts(calls, test.folder()), 2);
		test.check("three reads differing only in file name the one files=[...] read", text::contains(last,
			"note: 3 ft_show calls in a row differ only in file; ONE ft_show call takes them all, and the rest: "
			"files=[\"a.txt\",\"b.txt\",\"c.txt\"] base=\"" + test.folder() + "\"") && !text::contains(last, EACH_TOOL), last);
	}

	void startLog(testCase& test) {
		test.write("app.log", "2026-12-09 10:00:00 INFO starting\n");
	}

	// Another writer of app.log. It sets the time of its change ahead, so that the change is a recent one also to a
	// read that comes late on a busy machine.
	toolCall appending(const testCase& test) {
		const std::string code = "import os, time\n"
			"with open('app.log', 'a') as log: log.write('2026-12-09 10:00:01 INFO ready\\n')\n"
			"os.utime('app.log', (time.time() + 30, time.time() + 30))";
		const Json arguments = Json::list({"-c", code});
		return {"ft_exec", Json::object({{"command", "python3"}, {"args", arguments}, {"base", test.folder()}})};
	}

	toolCall reading(const testCase& test, const std::string& name) {
		return {"ft_show", Json::object({{"file", test.pathOf(name)}})};
	}

	toolCall readingEnd(const testCase& test, const std::string& name, int lines) {
		return {"ft_show", Json::object({{"file", test.pathOf(name)}, {"last", lines}})};
	}

	toolCall searching(const testCase& test) {
		return {"ft_grep", Json::object({{"pattern", "ready"}, {"files", Json::list({test.pathOf("app.log")})}})};
	}

	bool saysNeither(const std::string& texts) {
		return !text::contains(texts, WAIT_TOOL) && !text::contains(texts, BEING_WRITTEN);
	}

	std::string waitForReady(const testCase& test) {
		return "ft_wait line=\"ready\" in=\"" + test.pathOf("app.log") + "\"";
	}

	// The log is appended to between two tails in one session: both notes. A file unchanged for a minute, read twice the
	// same way, gets neither.
	void tailsOfAGrowingLog(testCase& test) {
		startLog(test);
		test.write("old.log", "2026-12-09 09:00:00 INFO done\n");
		test.setTime("old.log", wallClock::now() - 60);
		const toolCall tail = {"ft_tail", Json::object({{"file", test.pathOf("app.log")}})};
		const toolCall readOld = readingEnd(test, "old.log", 5);
		const Strings texts = sessionTexts({tail, appending(test), tail, readOld, readOld}, test.folder());
		const std::string second = textAt(texts, 2);
		test.check("a second tail of a file being written names the ft_wait call",
			text::contains(second, "note: this file's end was read") && text::contains(second,
				"ft_wait line=\"<a PCRE for the line you expect>\" in=\"" + test.pathOf("app.log") + "\""), second);
		test.check("a tail of a file changed a moment ago says it may still be written", regex::matches(
			"~note: " + regex::quoted(test.pathOf("app.log")) + " changed \\ds ago and may still be written~", second), second);
		test.check("the first tail is no poll", !text::contains(textAt(texts, 0), WAIT_FOR_LINE), textAt(texts, 0));
		const std::string unchanged = textAt(texts, 3) + textAt(texts, 4);
		test.check("a file unchanged for a minute, read twice, gets neither note",
			texts.size() == 5 && saysNeither(unchanged), unchanged);
	}

	// Any read that reaches the end counts, a whole show or a grep as much as a tail, when the file changed between the
	// two reads; a read of a file nothing wrote since is a second question, not a poll.
	void readsOfAGrowingLog(testCase& test) {
		startLog(test);
		const toolCall whole = reading(test, "app.log");
		const toolCall append = appending(test);
		const Strings texts = sessionTexts({whole, append, whole, append, searching(test), searching(test)}, test.folder());
		test.check("a second whole read of a file being written is a poll too",
			text::contains(textAt(texts, 2), WAIT_FOR_LINE), textAt(texts, 2));
		test.check("a grep of a file whose end was just read names ft_wait with its pattern",
			text::contains(textAt(texts, 4), waitForReady(test)), textAt(texts, 4));
		test.check("a read of a file nothing wrote since its last read is no poll",
			texts.size() == 6 && !text::contains(textAt(texts, 5), WAIT_FOR_LINE), textAt(texts, 5));
	}

	// A file ft wrote itself is no other writer's.
	void ownFileReadBack(testCase& test) {
		const std::string mine = test.pathOf("mine.txt");
		const toolCall writing = {"ft_write", Json::object({{"file", mine}, {"content", "one\n"}})};
		const Strings texts = sessionTexts({writing, reading(test, mine), reading(test, mine)}, test.folder());
		const std::string reads = textAt(texts, 1) + textAt(texts, 2);
		test.check("a file ft wrote, read back twice, gets neither note", texts.size() == 3 && saysNeither(reads), reads);
	}

	void pollThatGoesOn(testCase& test) {
		startLog(test);
		const toolCall tail = readingEnd(test, "app.log", 1);
		const toolCall append = appending(test);
		const Strings polled = sessionTexts({tail, append, tail, append, tail}, test.folder());
		test.check("a poll goes on without the ft_wait call said again", polled.size() == 5
			&& text::contains(textAt(polled, 2), WAIT_FOR_LINE) && !text::contains(textAt(polled, 4), WAIT_FOR_LINE),
			shown(polled));
		const toolCall wait = {"ft_wait",
			Json::object({{"line", "ready"}, {"in", test.pathOf("app.log")}, {"from_start", true}})};
		const Strings waited = sessionTexts({tail, append, wait, tail, append, tail}, test.folder());
		test.check("a read after an ft_wait on the file is no poll, a later one is", waited.size() == 6
			&& !text::contains(textAt(waited, 3), WAIT_FOR_LINE) && text::contains(textAt(waited, 5), WAIT_FOR_LINE),
			shown(waited));
	}

	toolCall pipeOf(const testCase& test, std::initializer_list<Json> steps) {
		return {"ft_pipe", Json::object({{"base", test.folder()}, {"steps", Json::list(steps)}})};
	}

	void pollsInAPipe(testCase& test) {
		startLog(test);
		const toolCall append = appending(test);
		const toolCall show = pipeOf(test, {step("show", {{"file", "app.log"}})});
		const Strings piped = sessionTexts({readingEnd(test, "app.log", 1), append, show}, test.folder());
		test.check("a file changed a moment ago, read as a pipe step, says it may still be written too, before the reply",
			piped.size() == 3 && regex::matches("~^note: (\\S*app\\.log) changed \\ds ago and may still be written; "
				"ft_wait change=\"\\1\" waits for its next change\\n~", textAt(piped, 2)), shown(piped));
		const Json search = step("grep", {{"files", Json::list({"app.log"})}, {"pattern", "ready"}});
		const toolCall look = pipeOf(test, {search});
		const Strings polled = sessionTexts({look, append, look}, test.folder());
		test.check("a poll made of pipe steps names the ft_wait call too", polled.size() == 3
			&& !text::contains(textAt(polled, 0), WAIT_FOR_LINE) && text::contains(textAt(polled, 2), waitForReady(test)),
			shown(polled));
		test.check("and a log that grew since a grep read it may still be written",
			regex::matches("~^note: \\S*app\\.log changed \\ds ago and may still be written~", textAt(polled, 2)),
			shown(polled));
		const Json wait = step("wait", {{"line", "ready"}, {"in", "app.log"}, {"from_start", true}});
		const Strings waited = sessionTexts({look, append, pipeOf(test, {wait, search})}, test.folder());
		test.check("but not one whose own call waited for the line",
			waited.size() == 3 && !text::contains(textAt(waited, 2), WAIT_FOR_LINE), shown(waited));
	}

	void firstReads(testCase& test) {
		test.write("task.md", "made whole\n");
		test.write("held.log", "first\n");
		const int held = ::open("held.log", O_WRONLY | O_APPEND | O_CLOEXEC);
		const Strings texts = sessionTexts({reading(test, "task.md"), reading(test, "held.log")}, test.folder());
		::close(held);
		test.check("a file only just made gets no note that it is being written",
			!texts.empty() && !text::contains(textAt(texts, 0), BEING_WRITTEN), shown(texts));
		test.check("a file some process holds open for writing gets it on the first read",
			text::contains(textAt(texts, 1), "held.log changed"), shown(texts));
	}

	void sameStatusCall(testCase& test) {
		const fakeServer daemon = fakeServer::ofFolder(test.newFolder());
		const auto portCall = [](int port) -> toolCall { return {"ft_port", Json::object({{"port", port}})}; };
		const toolCall look = portCall(daemon.port());
		Strings texts = sessionTexts({look, look, portCall(daemon.port() + 1)}, test.folder());
		test.check("a second identical ft_port call names the ft_wait call",
			text::contains(textAt(texts, 1), "note: the same ft_port call ran")
			&& text::contains(textAt(texts, 1), "ft_wait port=" + daemon.portText()), textAt(texts, 1));
		const std::string others = textAt(texts, 0) + textAt(texts, 2);
		test.check("the first ft_port call and a different one are no poll", !text::contains(others, WAIT_TOOL), others);
		texts = sessionTexts({look, look, look}, test.folder());
		test.check("a third identical call names it no second time", texts.size() == 3
			&& text::contains(textAt(texts, 1), WAIT_TOOL) && !text::contains(textAt(texts, 2), WAIT_TOOL), shown(texts));
	}

	const std::string POLL_WORDS = "ONE call checks until it holds";

	void samePage(testCase& test) {
		const fakeServer daemon = fakeServer::ofFolder(test.newFolder());
		const std::string url = daemon.url() + "/";
		const Json page = Json::object({{"url", url}});
		mcpClient server(mcpSuite::serverOptions());
		server.call("ft_http", page);
		const Strings notes = server.notesOf("ft_http", page, POLL_WORDS);
		test.check("a repeated ft_http call names ft_wait http with a status", notes.size() == 1
			&& text::contains(textAt(notes, 0), "ft_wait http=\"" + url + "\" status=200"), text::join(" | ", notes));
	}

	// Calls ten seconds apart are no poll, so this one has to let them pass.
	void pollAfterAPause(testCase& test) {
		constexpr double SECONDS_PAST_A_POLL = 11;
		mcpClient server(mcpSuite::serverOptions());
		Json adviceCounts = Json::list();
		const auto countAdvice = [&](int calls) {
			for(int call = 0; call < calls; call++) {
				adviceCounts.push(server.notesOf("ft_port", Json::object({{"port", 1}}), POLL_WORDS).size());
			}
		};
		const Json laterCall = Json::object({{"pattern", "x"}});
		countAdvice(3);
		server.call("ft_ps", laterCall);
		wallClock::sleep(SECONDS_PAST_A_POLL);
		test.check("the same call made much later is no poll", server.notesOf("ft_ps", laterCall, POLL_WORDS).empty());
		countAdvice(2);
		test.same("a poll begun again after a pause names it again", adviceCounts, Json::list({0, 1, 0, 0, 1}));
	}

	// Advice in the same words is given once a session, in a pipe and in a call of its own.
	void adviceOnce(testCase& test) {
		for(int size = 1; size <= 20; size++) test.write("sized/s" + std::to_string(size), text::repeat("x", size));
		mcpClient server(mcpSuite::serverOptions());
		const Json listing = Json::object({{"paths", Json::list({"sized"})}});
		const Json step = mcpCalls::step("ls", listing.fields());
		const std::string words = "near a limit";
		const Strings first = server.notesOf("ft_pipe", Json::object({{"steps", Json::list({step, step})}}), words);
		const Strings later = server.notesOf("ft_ls", listing, words);
		test.check("the advice on a count by size is given once a session", first.size() == 1 && later.empty(),
			shown(first) + shown(later));
	}

	const testGroup GROUP("mcp", {{"three alike calls", threeAlikeCalls}, {"loops apart", loopsApart},
		{"the description of ft_exec", descriptionOfExec}, {"reads one by one", readsOneByOne},
		{"tails of a growing log", tailsOfAGrowingLog}, {"reads of a growing log", readsOfAGrowingLog},
		{"a file of its own read back", ownFileReadBack}, {"a poll that goes on", pollThatGoesOn},
		{"polls in a pipe", pollsInAPipe}, {"first reads", firstReads}, {"the same status call", sameStatusCall},
		{"the same page", samePage}, {"a poll after a pause", pollAfterAPause}, {"advice given once", adviceOnce}});
}
