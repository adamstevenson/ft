// What a process holds: /proc's magic links to its open files, deleted ones among them, the modes they are open in, and
// its command line, environment and limits as ft ps shows them.
#include "files.h"
#include "folderCalls.h"
#include "regex.h"
#include "startedProgram.h"
#include "testCase.h"
#include "testEnvironment.h"

namespace {
	// It writes 256 bytes, unlinks the file and keeps it open, beside a log opened to append and a file opened to read.
	startedProgram startedHolder(testCase& test) {
		test.write("content.txt", text::repeat("abcdefg\n", 32));
		test.write("input.txt", "in\n");
		startedProgram holder({"/bin/sh", "-c", "exec 3<>held.txt 4>>app.log 5<input.txt; cat content.txt >&3; rm held.txt;"
			" echo ready; exec sleep 60"}, {.isSpokenTo = true});
		if(holder.line() != "ready") test.stop("the holder did not open its files");
		// Until then it is still the shell, which may hold a file of its own open.
		waitFor([&holder]() {
			return text::startsWith(files::read("/proc/" + holder.pidText() + "/cmdline").value_or(""), "sleep");
		});
		return holder;
	}

	void deletedFile(testCase& test) {
		const startedProgram holder = startedHolder(test);
		const std::string link = "/proc/" + holder.pidText() + "/fd/3";
		const programAnswer stat = test.ft({"stat", "--detail", link});
		test.check("stat on a /proc fd link reports the deleted file it reaches, not the link", stat.exit == 0
			&& stat.says("fd 3 of pid " + holder.pidText() + " -> " + test.pathOf("held.txt") + " (deleted)")
			&& stat.says("256 bytes") && !stat.says("broken"), stat.all());
		const programAnswer shown = test.ft({"show", link});
		test.check("show reads a deleted file through its /proc fd link",
			shown.exit == 0 && shown.says("32:abcdefg") && shown.says("note: read through fd"), shown.all());
		const programAnswer measured = test.ft({"du", link});
		test.check("du measures the file a /proc fd link reaches",
			measured.exit == 0 && text::startsWith(measured.output, "256 bytes in 1 file"), measured.all());
		const programAnswer listed = test.ft({"ls", "--detail", link});
		test.check("ls detail sizes the file a /proc fd link reaches, and never calls it broken",
			listed.exit == 0 && regex::matches(R"(~^\s+256  ~m)", listed.output) && !listed.says("broken"), listed.all());
	}

	void openFiles(testCase& test) {
		const startedProgram holder = startedHolder(test);
		const std::string pid = holder.pidText();
		const programAnswer detail = test.ft({"ps", "--pid", pid, "--detail"});
		test.check("ps detail lists each open file with its fd and mode", detail.exit == 0
			&& regex::matches(R"(~file fd \d+ append )" + regex::quoted(test.pathOf("app.log")) + "$~m", detail.output)
			&& regex::matches(R"(~file fd \d+ r )" + regex::quoted(test.pathOf("input.txt")) + "$~m", detail.output),
			detail.all());
		test.check("ps detail shows the bytes a deleted open file holds", regex::matches(R"(~file fd \d+ rw )"
			+ regex::quoted(test.pathOf("held.txt")) + R"( \(deleted\), 256 bytes~)", detail.output), detail.output);
		const programAnswer based = folderCalls::ft(test, {"ps", "--pid", pid, "--detail"});
		test.check("ps detail prints the open files under base relative to it, as ls does",
			based.exit == 0 && regex::matches(R"(~file fd \d+ append app\.log$~m)", based.output), based.all());
		const programAnswer holding = test.ft({"ps", "--holding", "app.log"});
		test.check("ps holding counts an append descriptor as writing", holding.exit == 0 && holding.says("1 writing")
			&& regex::matches(R"(~\s\d+\s+append\s~)", holding.output), holding.all());
		const programAnswer deleted = test.ft({"ps", "--deleted", test.folder()});
		test.check("ps deleted shows the descriptor's mode beside its bytes",
			deleted.exit == 0 && regex::matches(R"(~256B\s+)" + pid + R"(\s+\d+\s+rw\s~)", deleted.output), deleted.all());
		const programAnswer ofOne = test.ft({"ps", "--deleted", "--pid", pid});
		test.check("ps deleted with a pid lists what that process holds alone", ofOne.exit == 0
			&& text::startsWith(ofOne.output, "1 deleted file is still held open") && ofOne.says("held.txt"), ofOne.all());
		const programAnswer nobody = test.ft({"ps", "--holding", "--pattern", "no-such-holder", "app.log"});
		test.check("ps holding with a pattern no holder matches says so", nobody.exit == 2
			&& text::startsWith(nobody.output, "no process matching no-such-holder has "), nobody.all());
	}

	void longCommandLine(testCase& test) {
		const startedProgram sleeper = startedProgram::sleeper({text::repeat("filler", 40), "--tail-ftclip"});
		const programAnswer run = test.ft({"ps", "--clip", "80", "--pid", sleeper.pidText()});
		test.check("ps keeps the head and the tail of a long command line",
			run.says(" … ") && run.says("--tail-ftclip") && run.says("/bin/sh"), run.all());
	}

	void environmentAndLimits(testCase& test) {
		const startedProgram plain = startedProgram::sleeper({"plain"},
			{.environment = testEnvironment::with({{"API_TOKEN", "abcd1234efgh5678"}})});
		const programAnswer detail = test.ft({"ps", "--pid", plain.pidText(), "--detail"});
		test.check("ps detail counts the environment and its secret-shaped values, and names ft_env", detail.exit == 0
			&& regex::matches(R"(~^\s+environment \d+ variables?, \d+ secret-shaped \(ft_env pid=)" + plain.pidText()
				+ R"(\)$~m)", detail.output), detail.all());
		test.check("ps detail adds no limits line for a process whose limits are all its parent's",
			detail.exit == 0 && !regex::matches(R"(~^\s+limits ~m)", detail.output), detail.all());
		startedProgram limited({"bash", "-c", "ulimit -S -t 450; echo ready; exec sleep 30"}, {.isSpokenTo = true});
		if(limited.line() != "ready") test.stop("no process with a limit");
		const programAnswer own = test.ft({"ps", "--pid", limited.pidText(), "--detail"});
		test.check("ps detail names the limits a process was started under that its parent does not have", own.exit == 0
			&& regex::matches(R"(~^\s+limits cpu time soft 450 seconds, hard \S+( seconds)?, not its parent's \(ft_limits pid=)"
				+ limited.pidText() + R"(\)$~m)", own.output), own.all());
	}

	const testGroup GROUP("unit", {{"ps and a deleted file still open", deletedFile}, {"ps of open files", openFiles},
		{"ps of a long command line", longCommandLine}, {"ps of an environment and limits", environmentAndLimits}});
}
