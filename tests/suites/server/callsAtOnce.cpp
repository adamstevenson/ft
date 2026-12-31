// Several calls at once: none waits for another, unless one of the two writes what the other may read, and each is
// stopped by itself.
#include "files.h"
#include "serverChecks.h"
#include "testEnvironment.h"
#include "wallClock.h"

#include <algorithm>
#include <csignal>
#include <map>
#include <thread>

using serverChecks::endlessCalls;
using serverChecks::programCall;

namespace {
	const std::string PING = R"({"jsonrpc":"2.0","id":"ping","method":"ping"})";
	const Json SHOW_EDITED = Json::object({{"file", "edited.php"}});
	// A program that ignores SIGTERM is killed after five seconds.
	constexpr double LONGEST_STOP = 30;

	Json python(const std::string& code) {
		return programCall("python3", {"-c", code});
	}

	// Sleeps so many seconds and prints the words.
	Json sleeping(double seconds, const std::string& words) {
		return python("import time; time.sleep(" + std::to_string(seconds) + "); print(\"" + words + "\")");
	}

	// Leaves its pid in the file and runs on, whatever it is asked.
	Json staying(const std::string& pidFile) {
		return python("import os, signal, time; signal.signal(signal.SIGTERM, signal.SIG_IGN); "
			"open(\"new-" + pidFile + "\", \"w\").write(str(os.getpid())); "
			"os.rename(\"new-" + pidFile + "\", \"" + pidFile + "\"); time.sleep(60)");
	}

	Json replacing(const std::string& file, const std::string& anchor, const std::string& with) {
		return Json::object({{file,
			Json::list({Json::object({{"op", "replace"}, {"anchor", anchor}, {"with", with}})})}});
	}

	std::string textOf(const Json& message) {
		const Json& content = message["result"]["content"];
		if(content.size() == 0) return "";
		return content.at(0)["text"].text();
	}

	// The texts of the next replies by the id of their call.
	std::map<long long, std::string> nextTexts(mcpClient& server, int count) {
		std::map<long long, std::string> texts;
		for(int reply = 0; reply < count; reply++) {
			const Json message = server.nextReply();
			texts[message["id"].integer()] = textOf(message);
		}
		return texts;
	}

	bool runs(const testCase& test, const std::string& pidFile) {
		const std::string pid = test.read(pidFile);
		if(pid.empty()) return false;
		const std::string status = test.read("/proc/" + pid + "/stat");
		return !status.empty() && !text::contains(status, ") Z ");
	}

	void besideASlowCall(testCase& test) {
		test.write("two.txt", "one\ntwo\n");
		mcpClient server(serverChecks::atHome(test));
		server.ask("ft_exec", sleeping(5, "slept"));
		server.ask("ft_ls", Json::object({{"paths", Json::list({"."})}}));
		const Json listed = server.nextReply();
		test.same("a call sent after a slow one is answered first", listed["id"], 2);
		test.check("with its own answer", text::contains(textOf(listed), "two.txt"), listed.plain());
		const Json slept = server.nextReply();
		test.check("and the slow one is answered under its id", slept["id"] == Json(1)
			&& text::contains(textOf(slept), "slept"), slept.plain());
	}

	void tenPrograms(testCase& test) {
		constexpr int COUNT = 10;
		constexpr double SECONDS = 2;
		mcpClient server(serverChecks::atHome(test));
		const double started = wallClock::preciseNow();
		for(int id = 1; id <= COUNT; id++) server.ask("ft_exec", sleeping(SECONDS, "program " + std::to_string(id) + "."));
		const std::map<long long, std::string> texts = nextTexts(server, COUNT);
		const double took = wallClock::preciseNow() - started;
		Strings wrong;
		for(int id = 1; id <= COUNT; id++) {
			const auto answer = texts.find(id);
			if(answer != texts.end() && text::contains(answer->second, "program " + std::to_string(id) + ".")) continue;
			wrong.push_back(std::to_string(id));
		}
		test.same("each of ten programs at once gives its own output under its own id", wrong, Strings{});
		test.check("and they run side by side", took < COUNT * SECONDS / 2, std::to_string(took));
	}

	// Each program counts those that run beside it.
	void moreProgramsThanFit(testCase& test) {
		const int most = std::clamp(static_cast<int>(std::thread::hardware_concurrency()) / 4, 4, 32);
		const int count = most + 5;
		test.write("running/.keep", "");
		const Json program = python("import os, time; mine = \"running/\" + str(os.getpid()); open(mine, \"w\").close(); "
			"time.sleep(1); print(\"beside\", len(os.listdir(\"running\")) - 1); os.remove(mine)");
		mcpClient server(serverChecks::atHome(test));
		for(int id = 1; id <= count; id++) server.ask("ft_exec", program);
		server.ask("ft_ls", Json::object({{"paths", Json::list({"running"})}}));
		test.same("a read is answered while programs wait for their turn", server.nextReply()["id"], count + 1);
		int highest = 0;
		for(const auto& [id, printed] : nextTexts(server, count)) {
			const std::size_t at = printed.find("beside ");
			if(at == text::npos) test.stop("a program that waited did not run: " + printed);
			highest = std::max(highest, static_cast<int>(text::toInteger(text::trim(printed.substr(at + 7)))));
		}
		test.check("no more programs run at once than a quarter of the processors", highest <= most,
			std::to_string(highest) + " ran, " + std::to_string(most) + " may");
		test.check("but several do", highest > 1, std::to_string(highest));
	}

	void oneOfTwo(testCase& test) {
		const endlessCalls calls(test);
		mcpClient server(calls.options());
		server.ask("ft_exec", calls.program());
		server.ask("ft_exec", sleeping(2, "ran on"));
		if(!calls.comesToRun()) test.stop("the first program does not run");
		server.cancel(1);
		test.check("of two slow calls the one taken back ends", calls.comesToEnd());
		const Json other = server.nextReply();
		test.check("and the other ends well", other["id"] == Json(2) && text::startsWith(textOf(other), "exit 0")
			&& text::contains(textOf(other), "ran on"), other.plain());
	}

	std::string takingBack(int id) {
		return Json::object({{"jsonrpc", "2.0"}, {"method", "notifications/cancelled"},
			{"params", Json::object({{"requestId", id}})}}).plain();
	}

	void takenBackTogether(testCase& test) {
		const endlessCalls calls(test);
		mcpClient server(calls.options());
		server.ask("ft_exec", staying("stays"));
		if(!waitFor([&]() { return runs(test, "stays"); })) test.stop("the program does not run");
		server.ask("ft_batch", calls.edit());
		server.ask("ft_write", Json::object({{"file", "edited.php"}, {"content", "<?php\n"}, {"force", true}}));
		const double cancelled = wallClock::preciseNow();
		server.write(takingBack(1) + "\n" + takingBack(3) + "\n" + PING);
		const Json answered = server.nextReply();
		const double took = wallClock::preciseNow() - cancelled;
		test.check("a ping is answered while a program that ignores SIGTERM is stopped",
			answered["id"] == Json("ping") && took < 4, answered.plain() + " after " + std::to_string(took));
		test.check("the program is killed", waitFor([&]() { return !runs(test, "stays"); }, LONGEST_STOP));
		if(!calls.comesToRun()) test.stop("the edit that waited for the program is not checked");
		server.cancel(1);
		const mcpClient::reply shown = server.call("ft_show", SHOW_EDITED);
		test.check("the write that waited is not made", shown.says("echo 1;") && !calls.isEditMade(), shown.text);
	}

	void pipedInput(testCase& test) {
		mcpClient server(serverChecks::atHome(test));
		server.ask("ft_exec", sleeping(3, "slept"));
		server.ask("ft_exec", python("import sys; print(\"read \" + sys.stdin.read())")
			.with(Json::object({{"stdin", "what was piped"}})));
		const Json first = server.nextReply();
		test.check("a program reads its stdin to the end beside a slow one", first["id"] == Json(2)
			&& text::contains(textOf(first), "read what was piped"), first.plain());
	}

	void manyEdits(testCase& test) {
		constexpr int COUNT = 20;
		Strings before;
		Strings after;
		for(int line = 1; line <= COUNT; line++) {
			before.push_back("line " + std::to_string(line) + ".");
			after.push_back("edited " + std::to_string(line) + ".");
		}
		test.write("lines.txt", text::join("\n", before) + "\n");
		mcpClient server(serverChecks::atHome(test));
		for(int line = 0; line < COUNT; line++) server.ask("ft_batch", replacing("lines.txt", before[line], after[line]));
		nextTexts(server, COUNT);
		test.same("edits of one file that are sent at once are all in it", test.read("lines.txt"),
			text::join("\n", after) + "\n");
	}

	void readAfterEdit(testCase& test) {
		test.write("notes.txt", "old words\n");
		test.makeLink("notes.txt", "alias.txt");
		mcpClient server(serverChecks::atHome(test));
		Strings stale;
		for(int turn = 0; turn < 10; turn++) {
			const std::string words = "words " + std::to_string(turn) + ".";
			server.ask("ft_write", Json::object({{"file", "notes.txt"}, {"content", words + "\n"}, {"force", true}}));
			server.ask("ft_show", Json::object({{"file", "alias.txt"}}));
			server.ask("ft_exec", python("print(open(\"notes.txt\").read())"));
			for(const auto& [id, shown] : nextTexts(server, 3)) {
				if(id % 3 != 1 && !text::contains(shown, words)) stale.push_back(shown);
			}
		}
		test.same("a read and a program sent right after a write see what it wrote", stale, Strings{});
		server.ask("ft_batch", replacing("notes.txt", "words 9.", "words of the edit"));
		server.ask("ft_show", Json::object({{"file", "notes.txt"}}));
		const std::string shown = nextTexts(server, 2).rbegin()->second;
		test.check("and so does a read after an edit", text::contains(shown, "words of the edit"), shown);
	}

	// The read is held up by an edit of the other file that it names, so the write comes to its turn long before it.
	void writeAfterRead(testCase& test) {
		const endlessCalls calls(test);
		test.write("notes.txt", "old words\n");
		mcpClient server(calls.options());
		server.ask("ft_batch", calls.edit());
		if(!calls.comesToRun()) test.stop("the edit is not checked");
		server.ask("ft_grep", Json::object({{"files", Json::list({"edited.php", "notes.txt"})}, {"pattern", "words"}}));
		server.ask("ft_write", Json::object({{"file", "notes.txt"}, {"content", "new words\n"}, {"force", true}}));
		const Json early = server.nextReply(1);
		test.check("a write waits for a read of its file that was sent before", early.isNull(), early.plain());
		// The edit, two calls before the last one.
		server.cancel(2);
		std::map<long long, std::string> texts = nextTexts(server, 2);
		test.check("which sees the file as it was", text::contains(texts[2], "old words"), texts[2]);
		test.same("and then the write is made", test.read("notes.txt"), "new words\n");
	}

	void writeAfterProgram(testCase& test) {
		test.write("notes.txt", "old words\n");
		mcpClient server(serverChecks::atHome(test));
		server.ask("ft_exec", python("import time; time.sleep(2); print(open(\"notes.txt\").read())"));
		server.ask("ft_batch", replacing("notes.txt", "old words", "new words"));
		server.ask("ft_show", Json::object({{"file", "notes.txt"}}));
		std::map<long long, std::string> texts = nextTexts(server, 3);
		test.check("an edit changes no file under a program that was sent before", text::contains(texts[1], "old words"),
			texts[1]);
		test.check("and a read sent after the edit sees it", text::contains(texts[3], "new words"), texts[3]);
	}

	// The program holds up the link, so nobody knows where it leads when the calls after it are sent.
	void askForALateLink(mcpClient& server, const std::string& target) {
		server.ask("ft_exec", sleeping(1, "slept"));
		server.ask("ft_link", Json::object({{"target", target}, {"link", "late.txt"}}));
	}

	void readThroughALateLink(testCase& test) {
		const endlessCalls calls(test);
		mcpClient server(calls.options());
		askForALateLink(server, "edited.php");
		server.ask("ft_batch", calls.edit());
		server.ask("ft_show", Json::object({{"file", "late.txt"}}));
		nextTexts(server, 2);
		if(!calls.comesToRun()) test.stop("the edit is not checked");
		const Json early = server.nextReply(1);
		test.check("a read through a link that is not made yet waits for the edit of its target", early.isNull(),
			early.plain());
		// The edit, one call before the last one.
		server.cancel(1);
		const mcpClient::reply shown = server.answer();
		test.check("and is answered after it", shown.says("echo 1;"), shown.text);
	}

	void writeThroughALateLink(testCase& test) {
		test.write("notes.txt", "old words\n");
		mcpClient server(serverChecks::atHome(test));
		askForALateLink(server, "notes.txt");
		server.ask("ft_batch", replacing("late.txt", "old words", "new words"));
		server.ask("ft_show", Json::object({{"file", "notes.txt"}}));
		std::map<long long, std::string> texts = nextTexts(server, 4);
		test.check("a read sees what was written through a link that was not made yet",
			text::contains(texts[4], "new words"), texts[3] + " | " + texts[4]);
	}

	// If the write waited for it, both would stand still until the time is up.
	void writeThatIsWaitedFor(testCase& test) {
		mcpClient server(serverChecks::atHome(test));
		server.ask("ft_wait", Json::object({{"file", "comes.txt"}, {"timeout", 20}}));
		server.ask("ft_write", Json::object({{"file", "comes.txt"}, {"content", "here\n"}}));
		std::map<long long, std::string> texts = nextTexts(server, 2);
		test.check("ft_wait sees the file that a later call writes", text::startsWith(texts[1], "met"), texts[1]);
	}

	void besideASlowEdit(testCase& test) {
		const endlessCalls calls(test);
		mcpClient server(calls.options());
		server.ask("ft_batch", calls.edit());
		if(!calls.comesToRun()) test.stop("the edit is not checked");
		const mcpClient::reply other = server.call("ft_write", Json::object({{"file", "other.txt"}, {"content", "x\n"}}));
		test.check("an edit holds up no write to another file", !other.isError && test.read("other.txt") == "x\n",
			other.text);
		server.ask("ft_show", SHOW_EDITED);
		const Json early = server.nextReply(1);
		test.check("but a read of its own file waits for it", early.isNull(), early.plain());
		server.cancel(2);
		const mcpClient::reply shown = server.answer();
		test.check("until it is taken back", shown.says("echo 1;"), shown.text);
	}

	// However a call names what the edit writes: above it, among others, in a step or in a glob.
	void namedInOtherWays(testCase& test) {
		const endlessCalls calls(test);
		test.write("apart/two.txt", "one\ntwo\n");
		mcpClient server(calls.options());
		server.ask("ft_batch", calls.edit());
		if(!calls.comesToRun()) test.stop("the edit is not checked");
		const Json hash = Json::object({{"tool", "hash"}, {"paths", Json::list({"apart/two.txt"})}});
		server.ask("ft_grep", Json::object({{"files", Json::list({"*.php"})}, {"pattern", "echo"}}));
		server.ask("ft_ls", Json::object({{"paths", Json::list({"apart", "."})}}));
		server.ask("ft_pipe", Json::object({{"steps", Json::list({hash})}}));
		server.ask("ft_cp", Json::object({{"from", "edited.php"}, {"to", "copy.php"}}));
		server.ask("ft_show", Json::object({{"file", "copy.php"}}));
		server.ask("ft_find", Json::object({{"paths", Json::list({"apart"})}}));
		test.same("a call that names another folder is answered beside an edit", server.nextReply()["id"], 7);
		const Json early = server.nextReply(1);
		test.check("those that name its file wait for it", early.isNull(), early.plain());
		server.cancel(6);
		std::map<long long, std::string> texts = nextTexts(server, 5);
		test.check("and are answered after it, in turn where one needs the other", text::contains(texts[2], "echo 1;")
			&& text::contains(texts[3], "two.txt") && !texts[4].empty() && text::contains(texts[6], "echo 1;"),
			texts[2] + " | " + texts[3] + " | " + texts[4] + " | " + texts[6]);
	}

	// Where a call works is found before it is handed on, and once for every folder of its path took minutes.
	void farBelowAFolder(testCase& test) {
		constexpr long long FOLDERS = 300000;
		constexpr double SECONDS = 5;
		mcpClient server(serverChecks::atHome(test));
		const std::string missing = test.folder() + "/" + text::repeat("a/", FOLDERS);
		const auto [refusal, seconds] = server.measured("ft_git_status", Json::object({{"dir", missing}}));
		test.check("a dir below many missing folders is refused", refusal.isError, refusal.text.substr(0, 500));
		test.check("which is said at once", seconds < SECONDS, std::to_string(seconds) + " s");
	}

	void endOfInput(testCase& test) {
		mcpClient server(serverChecks::atHome(test));
		server.ask("ft_exec", sleeping(2, "first"));
		server.ask("ft_exec", sleeping(1, "second"));
		server.server().closeInput();
		std::map<long long, std::string> texts = nextTexts(server, 2);
		test.check("calls that run when stdin ends are answered", text::contains(texts[1], "first")
			&& text::contains(texts[2], "second"), texts[1] + " | " + texts[2]);
		test.same("and the server ends after them", server.server().ending(15).exit, 0);
	}

	void endedByASignal(testCase& test) {
		mcpClient server(serverChecks::atHome(test));
		server.ask("ft_exec", staying("first"));
		server.ask("ft_exec", staying("second"));
		if(!waitFor([&]() { return runs(test, "first") && runs(test, "second"); })) {
			test.stop("the two programs do not run at once");
		}
		server.server().signal(SIGTERM);
		test.same("SIGTERM ends a server with two programs running", server.server().ending(15).signal, SIGTERM);
		test.check("and leaves none of them", waitFor([&]() { return !runs(test, "first") && !runs(test, "second"); },
			LONGEST_STOP));
	}

	const testGroup GROUP("server", {{"a call beside a slow one", besideASlowCall}, {"ten programs at once", tenPrograms},
		{"more programs than fit at once", moreProgramsThanFit},
		{"one of two slow calls taken back", oneOfTwo}, {"calls taken back together", takenBackTogether},
		{"input piped beside a slow call", pipedInput}, {"many edits of one file at once", manyEdits},
		{"a read sent right after a write", readAfterEdit}, {"a write sent right after a read", writeAfterRead},
		{"an edit sent right after a program", writeAfterProgram},
		{"a read through a link not made yet", readThroughALateLink},
		{"a write through a link not made yet", writeThroughALateLink},
		{"a write that an earlier call waits for", writeThatIsWaitedFor}, {"calls beside a slow edit", besideASlowEdit},
		{"calls that name a file in other ways", namedInOtherWays}, {"a dir with a long path", farBelowAFolder},
		{"the end of stdin with calls running", endOfInput}, {"SIGTERM with two programs running", endedByASignal}});
}
