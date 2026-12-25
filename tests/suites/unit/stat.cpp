// ft stat: a path in one line, or in detail: mode, content, links, times and mount.
#include "files.h"
#include "recordMode.h"
#include "regex.h"
#include "testCase.h"

#include <unistd.h>

namespace {
	void writeFiles(testCase& test) {
		test.write("stat/crlf.txt", "a\r\nb\r\n", 0640);
		test.write("stat/utf8.txt", "héllo\nworld");
		test.write("stat/blob.bin", std::string_view("\0\x01\x02\x03", 4));
		test.makeLink("step.txt", "stat/hop.txt");
		test.makeLink("crlf.txt", "stat/step.txt");
		test.makeLink("nowhere.txt", "stat/broken.txt");
	}

	void oneLine(testCase& test) {
		writeFiles(test);
		const programAnswer one = test.ft({"--relative-to", test.folder(), "stat", test.pathOf("stat/crlf.txt")},
			{.folder = "/"});
		test.check("stat describes a file in one line: kind, size, lines, age, mode, owner, encoding and endings",
			one.exit == 0 && text::countOf(one.output, "\n") == 1
			&& regex::matches("~^stat/crlf\\.txt: a file of 6 bytes, 2 lines, modified \\d+s ago; rw-r----- 640 "
				"\\S+:\\S+; ASCII, CRLF line endings$~", text::trim(one.output)), one.all());
		const programAnswer two = test.ft({"stat", "stat/crlf.txt", "stat/utf8.txt"});
		test.check("stat of several paths counts them, then one line each", two.exit == 0
			&& text::startsWith(two.output, "2 paths\nstat/crlf.txt: a file of 6 bytes") && text::countOf(two.output, "\n") == 3,
			two.all());
		const programAnswer broken = test.ft({"stat", "stat/broken.txt"});
		test.check("stat calls a broken symlink broken", broken.exit == 0
			&& text::startsWith(broken.output, "stat/broken.txt: a broken symlink to nowhere.txt"), broken.all());
		const programAnswer folder = test.ft({"stat", "stat"});
		test.check("stat of a folder counts its entries", folder.exit == 0
			&& text::startsWith(folder.output, "stat: a folder of 6 entries (3 files, 3 links)"), folder.all());
		const recordedCall record = recordedCall::of(test, {"stat", test.pathOf("stat/crlf.txt")}, {.folder = "/"});
		test.check("stat --records data is path, type, bytes, octal mode and ISO modified time",
			regex::matches("~^" + regex::quoted(test.pathOf("stat/crlf.txt"))
				+ "\\tfile\\t6\\t640\\t\\d{4}-\\d\\d-\\d\\dT\\d\\d:\\d\\d:\\d\\d~", record.data), record.printed);
	}

	void detail(testCase& test) {
		writeFiles(test);
		const programAnswer run = test.ft({"stat", "--detail", "stat/crlf.txt"});
		test.check("stat sums the path up in its first line", run.exit == 0
			&& text::startsWith(run.output, "stat/crlf.txt: a file of 6 bytes, 2 lines, modified "), run.all());
		test.check("stat gives the mode as letters, octal and words",
			regex::matches("~^mode\\s+rw-r----- 640: owner read/write, group read, others nothing$~m", run.output), run.output);
		test.check("stat reads text: encoding, line endings, final newline and lines",
			regex::matches("~^content\\s+text, ASCII, CRLF line endings, ends with a newline, 2 lines$~m", run.output),
			run.output);
		test.check("stat shows times as dates and ages",
			regex::matches("~^modified\\s+\\d{4}-\\d\\d-\\d\\d \\d\\d:\\d\\d:\\d\\d \\(\\d+s ago\\)$~m", run.output),
			run.output);
		test.check("stat shows the inode, links, owner and mount",
			regex::matches("~^inode\\s+\\d+, 1 hard link$~m", run.output)
			&& regex::matches("~^owner\\s+\\S+:\\S+ \\(uid \\d+, gid \\d+\\); you can read and write it$~m", run.output)
			&& regex::matches("~^device\\s+[0-9a-f]+:[0-9a-f]+, mounted at /\\S* \\(\\S+\\)$~m", run.output), run.output);
		const programAnswer utf8 = test.ft({"stat", "--detail", "stat/utf8.txt"});
		test.check("stat sees UTF-8 and a missing final newline",
			regex::matches("~^content\\s+text, UTF-8, LF line endings, no final newline, 2 lines$~m", utf8.output), utf8.output);
		const programAnswer blob = test.ft({"stat", "--detail", "stat/blob.bin"});
		test.check("stat calls a binary file binary", regex::matches("~^content\\s+binary~m", blob.output), blob.output);
	}

	void links(testCase& test) {
		writeFiles(test);
		const programAnswer chain = test.ft({"--relative-to", test.folder(), "stat", "--detail", test.pathOf("stat/hop.txt")},
			{.folder = "/"});
		test.check("stat follows a symlink chain to the final target and describes that", chain.exit == 0
			&& text::startsWith(chain.output, "stat/hop.txt: a symlink to a file of 6 bytes")
			&& regex::matches("~^links\\s+stat/hop\\.txt -> step\\.txt -> crlf\\.txt \\(final: stat/crlf\\.txt, a file of 6 "
				"bytes; relative targets, read from each link's folder\\)$~m", chain.output), chain.all());
		if(::link("stat/utf8.txt", "stat/twin.txt") != 0) test.stop("cannot link stat/twin.txt");
		const programAnswer twin = test.ft({"stat", "--detail", "stat/utf8.txt"});
		test.check("stat counts hard links", regex::matches("~^inode\\s+\\d+, 2 hard links~m", twin.output), twin.output);
	}

	void missingAndLocked(testCase& test) {
		writeFiles(test);
		const programAnswer missing = test.ft({"stat", "stat/none.txt"});
		test.check("stat of a missing path is an error", missing.exit == 1 && missing.complains("none.txt"), missing.errors);
		const programAnswer mixed = test.ft({"stat", "stat/none.txt", "stat/utf8.*", "stat/*.none"});
		test.check("stat expands a glob and names each missing path beside the others", mixed.exit == 0
			&& text::startsWith(mixed.output, "3 paths, 2 missing\n") && mixed.says("\nstat/utf8.txt: a file of ")
			&& mixed.says("\nMISSING  no such file or folder: stat/none.txt\nMISSING  no file matches stat/*.none"),
			mixed.all());
		if(::geteuid() == 0) return;
		test.write("locked.txt", "one\ntwo\n");
		files::setMode("locked.txt", 0);
		const programAnswer locked = test.ft({"stat", "locked.txt"});
		test.check("stat counts no lines in a file it may not read", locked.says("a file of 8 bytes, not readable, ")
			&& !locked.says("0 lines"), locked.all());
	}

	const testGroup GROUP("unit", {{"stat in one line", oneLine}, {"stat in detail", detail}, {"stat of links", links},
		{"stat of missing and locked files", missingAndLocked}});
}
