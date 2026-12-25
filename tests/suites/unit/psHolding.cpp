// ft ps --holding and --deleted: who has a file open, and the notes stat and du take from it.
#include "files.h"
#include "regex.h"
#include "startedProgram.h"
#include "testCase.h"

namespace {
	// Two processes with open/held.txt open: one appends to it, holds its lock and has the deleted open/gone.txt open
	// too, the other reads it.
	struct holders {
		startedProgram writer;
		startedProgram reader;

		std::string writerPid() const { return writer.pidText(); }
	};

	holders startHolders(testCase& test) {
		test.write("open/held.txt", "held\n");
		test.write("open/free.txt", "free\n");
		test.write("open/gone.txt", text::repeat("g", 5000));
		holders started = {
			startedProgram({"python3", "-c", "import fcntl, sys; held = open(sys.argv[1], 'a'); "
				"fcntl.flock(held, fcntl.LOCK_EX); gone = open(sys.argv[2]); print('ready', flush=True); "
				"sys.stdin.readline()", "open/held.txt", "open/gone.txt"}, {.isSpokenTo = true}),
			startedProgram({"/bin/sh", "-c", "exec 5< \"$0\"; echo ready; read line", "open/held.txt"}, {.isSpokenTo = true})};
		started.writer.line();
		started.reader.line();
		files::removeFile("open/gone.txt");
		return started;
	}

	void holding(testCase& test) {
		const holders started = startHolders(test);
		const std::string writer = started.writerPid();
		const programAnswer run = test.ft({"--relative-to", test.folder(), "ps", "--holding", test.pathOf("open/held.txt")},
			{.folder = "/"});
		test.check("ps holding says how many processes hold the file open, and who locks it, first", run.exit == 0
			&& regex::matches("~^2 processes hold open/held\\.txt open, 1 writing; pid " + writer + " holds a write lock~",
				run.output), run.all());
		test.check("ps holding lists each pid with its fd mode and command",
			regex::matches("~^\\s+" + writer + "\\s+\\d+\\s+append\\s+.*python3~m", run.output)
			&& regex::matches("~^\\s+" + started.reader.pidText() + "\\s+\\d+\\s+r\\s+.*/bin/sh~m", run.output), run.output);
		test.check("ps holding lists the lock with its holder",
			regex::matches("~lock: pid " + writer + " holds a FLOCK write lock~", run.output), run.output);
		test.check("ps holding says how long each holder has run and in which folder",
			regex::matches("~^\\s+" + writer + "\\s+.*python3.*  \\(up \\d+s in \\S+\\)$~m", run.output), run.output);
		const programAnswer under = test.ft({"ps", "--holding", "--recursive", "open"});
		test.check("ps holding recursive finds the open files under a folder", under.exit == 0 && under.says("open/held.txt")
			&& !under.says("free.txt"), under.all());
		const programAnswer nobody = test.ft({"ps", "--holding", "open/free.txt"});
		test.check("ps holding of a file nobody has open answers in a sentence, exit 2", nobody.exit == 2
			&& text::startsWith(nobody.output, "nobody has open/free.txt open"), nobody.all());
	}

	void deleted(testCase& test) {
		const holders started = startHolders(test);
		const programAnswer run = test.ft({"--relative-to", test.folder(), "ps", "--deleted", test.pathOf("open")},
			{.folder = "/"});
		test.check("ps deleted lists deleted files still held open, with their size and holder", run.exit == 0
			&& text::startsWith(run.output, "1 deleted file is still held open, keeping 5KB on disk")
			&& regex::matches("~^\\s+5KB\\s+" + started.writerPid() + "\\s+\\d+\\s+\\S+\\s+open/gone\\.txt\\s+.*python3~m",
				run.output), run.all());
		test.write("du/kept.txt", "kept\n");
		const programAnswer none = test.ft({"ps", "--deleted", "du"});
		test.check("ps deleted with nothing held answers in a sentence, exit 2", none.exit == 2
			&& none.says("no deleted file"), none.all());
		const programAnswer sized = test.ft({"du", "open"});
		test.check("du notes the space deleted files still held open keep under the folder", sized.exit == 0
			&& regex::matches("~^note: 5KB more is held by deleted files still open \\(ft_ps deleted=true\\)$~m",
				sized.output), sized.all());
		const programAnswer unheld = test.ft({"du", "du"});
		test.check("du says nothing of deleted files when none is held under the folder", unheld.exit == 0
			&& !unheld.says("deleted files"), unheld.all());
	}

	void stat(testCase& test) {
		const holders started = startHolders(test);
		const programAnswer held = test.ft({"stat", "--detail", "open/held.txt"});
		test.check("stat names the processes that hold a file open, with each fd and mode", held.exit == 0
			&& regex::matches("~^held\\s+open by 2 processes: pid \\d+ \\(.*fd \\d+, (append|r)\\)~m", held.output)
			&& regex::matches("~pid " + started.writerPid() + " \\([^\\n]*, fd \\d+, append\\)~", held.output), held.all());
		const programAnswer free = test.ft({"stat", "--detail", "open/free.txt"});
		test.check("stat says nothing of holders when no process holds the file", free.exit == 0
			&& !regex::matches("~^held\\s~m", free.output), free.all());
	}

	void misuse(testCase& test) {
		test.write("open/held.txt", "held\n");
		const programAnswer missing = test.ft({"ps", "--holding", "open/missing.txt"});
		test.check("ps holding of a missing path is an error", missing.exit == 1 && missing.complains("missing.txt"),
			missing.errors);
		const programAnswer pathless = test.ft({"ps", "--holding"});
		test.check("ps holding with no path is a usage error", pathless.exit == 1
			&& pathless.complains("usage: ft ps --holding"), pathless.errors);
		const programAnswer flagless = test.ft({"ps", "open/held.txt"});
		test.check("ps given a path without holding or deleted says which flag takes it", flagless.exit == 1
			&& flagless.complains("--holding") && flagless.complains("--deleted"), flagless.errors);
		const programAnswer open = test.ft({"open", "open/held.txt"});
		test.check("ft open points at ft ps in one line, exit 1", open.exit == 1 && open.output.empty()
			&& text::trim(open.errors) == "ft: ft open moved to ft ps --holding / --deleted", open.all());
		const programAnswer help = test.ft({"help", "open"});
		test.check("ft help open points at ft ps too", help.exit == 1 && help.complains("moved to ft ps --holding"),
			help.errors);
	}

	const testGroup GROUP("unit", {{"ps holding", holding}, {"ps deleted", deleted}, {"ps holders in stat", stat},
		{"ps holding misused", misuse}});
}
