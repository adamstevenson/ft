// ft df: the filesystems, whether a size fits, and the space deleted files still hold.
#include "files.h"
#include "recordMode.h"
#include "regex.h"
#include "startedProgram.h"
#include "testCase.h"

namespace {
	void filesystems(testCase& test) {
		const programAnswer run = test.ft({"df"});
		test.check("df says how many filesystems and which is fullest first", run.exit == 0
			&& regex::matches("~^\\d+ filesystems?; the fullest is \\S+ at \\d+% used~", run.output), run.all());
		test.check("df prints a row per filesystem with size, used, free and use%",
			regex::matches("~^MOUNT\\s+TYPE\\s+SIZE\\s+USED\\s+FREE\\s+USE%~m", run.output), run.output);
		test.check("df leaves out the pseudo filesystems", !regex::matches("~^/proc\\s~m", run.output)
			&& !regex::matches("~^/sys\\s~m", run.output), run.output);
		test.makeFolder("du");
		const programAnswer one = test.ft({"df", "du"});
		test.check("df --path names the mount that holds the path, with its free space", one.exit == 0
			&& regex::matches("~^du is on \\S+ \\(\\S+\\): \\S+ free of \\S+, \\d+% used$~m", one.output), one.all());
		const recordedCall record = recordedCall::of(test, {"df", "."});
		test.check("df --records data is mount TAB size TAB used TAB free TAB percent",
			regex::matches("~^/\\S*\\t\\d+\\t\\d+\\t\\d+\\t\\d+\\n$~", record.data), record.printed);
	}

	void sizeNeeded(testCase& test) {
		const programAnswer fits = test.ft({"df", "--need", "1K", "."});
		test.check("df --need says the size fits, and where", fits.exit == 0
			&& regex::matches("~^1KB fits on \\S+ \\(\\S+ free~", fits.output), fits.all());
		const programAnswer tooLarge = test.ft({"df", "--need", "900000T", "."});
		test.check("df --need says when it does not fit and how much is short, exit 2", tooLarge.exit == 2
			&& tooLarge.says("does not fit on") && tooLarge.says("short"), tooLarge.all());
		const programAnswer pastNumbers = test.ft({"df", "--need", "99999999999T", "."});
		test.check("df --need says a size past the largest number does not fit", pastNumbers.exit == 2
			&& text::startsWith(pastNumbers.output, "99999999999TB does not fit"), pastNumbers.all());
		const programAnswer bytes = test.ft({"df", "--need", "4096c", "."});
		test.check("df --need spells a size given with find's c in bytes", text::startsWith(bytes.output, "4096B fits on "),
			bytes.all());
		const programAnswer unread = test.ft({"df", "--need", "12X", "."});
		test.check("df --need refuses a size it cannot read", unread.exit == 1 && unread.complains("12X"), unread.errors);
		const programAnswer nowhere = test.ft({"df", "--need", "1M"});
		test.check("df --need needs a path to answer for", nowhere.exit == 1 && nowhere.complains("path"), nowhere.errors);
	}

	// df names the used space deleted files still held open keep on a filesystem, once it reaches a megabyte.
	void deletedFiles(testCase& test) {
		test.write("big.bin", text::repeat("b", 2 * 1048576));
		startedProgram holder({"/bin/sh", "-c", "exec 5< big.bin; rm big.bin; echo ready; read line"}, {.isSpokenTo = true});
		holder.line();
		const programAnswer held = test.ft({"df", "."});
		test.check("df notes the used space deleted files still held open keep", held.exit == 0 && regex::matches(
			"~^note: \\S+ of the used space on \\S+ is held by deleted files still open \\(ft_ps deleted=true\\)$~m",
			held.output), held.all());
		const programAnswer shared = test.ft({"df", "/dev/shm"});
		test.check("df says nothing of deleted files on a filesystem where none is held", !files::isFolder("/dev/shm")
			|| (shared.exit == 0 && !shared.says("deleted files")), shared.all());
	}

	const testGroup GROUP("unit", {{"df", filesystems}, {"df need", sizeNeeded}, {"df and deleted files", deletedFiles}});
}
