// ft encoding over folders: what is passed over, cannot be judged or is changed by another program meanwhile.
#include "editChecks.h"
#include "encodingFacts.h"
#include "files.h"
#include "openDescriptor.h"
#include "testEnvironment.h"

#include <csignal>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

namespace {
	const std::string CRLF = "one\r\ntwo\r\n";
	const std::string LF = "one\ntwo\n";

	// So long and all NUL bytes after its start, though it takes no room on the disk.
	void writeSparse(testCase& test, const std::string& name, long long size) {
		test.write(name, "start");
		if(::truncate(test.pathOf(name).c_str(), static_cast<off_t>(size)) != 0) test.stop("cannot make a sparse file");
	}

	void nothingToConvert(testCase& test) {
		test.write("docs/a.txt", LF);
		test.write("docs/node_modules/b.txt", CRLF);
		const programAnswer skipped = test.ft({"encoding", "--to-lf", "docs"});
		test.answers("a folder passed over is named where nothing needs converting", skipped, 2,
			"nothing to convert in 1 file; skipped docs/node_modules; name a path inside it to check it");
		test.check("and the answer is no error", !skipped.complains("internal"), skipped.all());
		test.write("docs/c.txt", CRLF);
		const programAnswer converted = test.ft({"encoding", "--to-lf", "docs"});
		test.answers("it is a note where something is converted", converted, 0, "converted 1 of 2 files");
		test.check("below the rows", text::contains(text::join("\n", converted.notes()), "skipped docs/node_modules"),
			converted.all());
		test.same("and nothing in it is", test.read("docs/node_modules/b.txt"), CRLF);
	}

	void closedFolder(testCase& test) {
		if(::geteuid() == 0) return;
		test.write("docs/a.txt", LF);
		test.makeFolder("docs/closed", 0000);
		const programAnswer run = test.ft({"encoding", "--to-lf", "docs"});
		test.makeFolder("docs/closed", 0700);
		test.answers("so is a folder that cannot be read", run, 2, "nothing to convert in 1 file; could not read docs/closed");
	}

	// The first file is held as another edit holds it, so ft waits before it puts the new content in its place.
	void changedAfterTheRead(testCase& test) {
		test.write("a.txt", CRLF);
		test.write("b.txt", CRLF);
		openDescriptor held(::open("a.txt", O_RDONLY | O_CLOEXEC));
		if(held.get() < 0 || ::flock(held.get(), LOCK_EX) != 0) test.stop("cannot lock a.txt");
		startedProgram conversion({builtPrograms::path("ft"), "encoding", "--to-lf", "a.txt", "b.txt"}, {.isSpokenTo = true});
		conversion.closeInput();
		const bool isWriting = waitFor([]() { return files::names(".").value_or(Strings{}).size() > 2; });
		test.append("b.txt", "three\r\n");
		held.close();
		const std::string answer = conversion.rest();
		test.check("the conversion had begun to write", isWriting, answer);
		test.same("a file changed after it was read ends the conversion", conversion.ending().exit, 1);
		test.check("which says so", text::contains(answer, "rewrote a.txt on disk: converted 1 of 2 files; b.txt is as it was")
			&& text::contains(answer, "it was changed by another program after it was read"), answer);
		test.same("the edit is kept", test.read("b.txt"), CRLF + "three\r\n");
		test.same("and the file before it is converted", test.read("a.txt"), LF);
	}

	void twoSpellings(testCase& test) {
		test.write("docs/a.txt", CRLF);
		test.makeLink("docs", "alias");
		const programAnswer run = test.ft({"encoding", "--to-lf", "docs/a.txt", test.pathOf("docs/a.txt"), "alias/a.txt", "docs"});
		test.answers("a file given in several spellings is converted once, by the first", run, 0,
			"rewrote docs/a.txt on disk: converted 1 of 1 file\n");
		test.same("with one row", run.rows(), "docs/a.txt: CRLF to LF (2 lines)\n");
		test.same("and is converted", test.read("docs/a.txt"), LF);
	}

	void heldContent(testCase& test) {
		constexpr long long LARGE = 40000000;
		constexpr long long ROOM_KILOBYTES = 200000;
		for(int number = 0; number < 8; number++) writeSparse(test, "docs/" + std::to_string(number) + ".bin", LARGE);
		test.write("docs/a.txt", CRLF);
		const programAnswer run = test.ft({"encoding", "--to-lf", "docs"}, {.dataKilobytes = ROOM_KILOBYTES});
		test.answers("a conversion does not hold the content of every file", run, 0, "converted 1 of 1 file");
		test.same("and converts", test.read("docs/a.txt"), LF);
	}

	void largeFiles(testCase& test) {
		test.write("docs/a.txt", CRLF);
		writeSparse(test, "docs/image.bin", encodingFacts::SIZE_LIMIT + 1);
		const programAnswer binary = test.ft({"encoding", "docs"});
		test.answers("a large binary is skipped as any other", binary, 0, "checked 2 files; 1 need attention");
		test.check("and counted", binary.says("1 binary file skipped") && binary.says("docs/image.bin: binary (NUL bytes), skipped"),
			binary.all());
		test.answers("one named directly is refused", test.ft({"encoding", "docs/image.bin"}), 1, "is over 64MB");
		test.answers("a conversion skips it too", test.ft({"encoding", "--to-lf", "docs"}), 0, "converted 1 of 1 file");

		test.write("docs/a.txt", CRLF);
		test.write("docs/log.txt", std::string(static_cast<std::size_t>(encodingFacts::SIZE_LIMIT) + 1, 'x'));
		const programAnswer text = test.ft({"encoding", "docs"});
		test.answers("a large text is left out of the check", text, 0, "docs/a.txt: ASCII");
		test.check("and named", text.says("; 1 file could not be read")
			&& text::contains(text::join("\n", text.notes()), "not checked: docs/log.txt (over 64MB)"), text.all());
		test.answers("a conversion is refused for it", test.ft({"encoding", "--to-lf", "docs"}), 1,
			"cannot read docs/log.txt (over 64MB); nothing was converted");
		test.same("and converts nothing", test.read("docs/a.txt"), CRLF);
	}

	void unreadableFile(testCase& test) {
		if(::geteuid() == 0) return;
		test.write("docs/a.txt", CRLF);
		test.write("docs/key.txt", CRLF, 0200);
		const programAnswer run = test.ft({"encoding", "docs"});
		test.answers("a file that cannot be read does not end the check", run, 0, "docs/a.txt: ASCII");
		test.check("and is named with the reason", text::contains(text::join("\n", run.notes()),
			"not checked: docs/key.txt (Permission denied)"), run.all());
		test.answers("a conversion is refused for it", test.ft({"encoding", "--to-lf", "docs"}), 1,
			"cannot read docs/key.txt (Permission denied); nothing was converted");
		test.same("and converts nothing", test.read("docs/a.txt"), CRLF);
		test.answers("a file named directly fails as before", test.ft({"encoding", "docs/a.txt", "docs/key.txt"}), 1,
			"cannot read docs/key.txt: Permission denied");
	}

	// A lease on the first file keeps ft waiting to open it, once it has listed the folder.
	void goneDuringTheWalk(testCase& test) {
		for(const Strings& flags : {Strings{}, Strings{"--to-lf"}}) {
			test.write("docs/a.txt", CRLF);
			test.write("docs/b.txt", CRLF);
			openDescriptor leased(::open("docs/a.txt", O_RDONLY | O_CLOEXEC));
			if(leased.get() < 0) test.stop("cannot open docs/a.txt");
			// The signal that asks for the lease back would end the test.
			if(::signal(SIGIO, SIG_IGN) == SIG_ERR) test.stop("cannot ignore SIGIO");
			// Not every filesystem has leases.
			if(::fcntl(leased.get(), F_SETLEASE, F_WRLCK) != 0) return;
			Strings command = {builtPrograms::path("ft"), "encoding"};
			command.insert(command.end(), flags.begin(), flags.end());
			command.push_back("docs");
			startedProgram walk(command, {.isSpokenTo = true});
			walk.closeInput();
			const bool isAsked = waitFor([&leased]() { return ::fcntl(leased.get(), F_GETLEASE) != F_WRLCK; });
			const bool isRemoved = files::removeFile("docs/b.txt");
			leased.close();
			const std::string answer = walk.rest();
			test.check("the file went during the walk", isAsked && isRemoved, answer);
			test.same("a file gone during the walk ends nothing", walk.ending().exit, 0);
			test.check("and is left out", text::contains(answer, "docs/a.txt: ") && text::contains(answer, "1 file")
				&& !text::contains(answer, "b.txt") && !text::contains(answer, "could not"), answer);
		}
	}

	const testGroup GROUP("edit", {{"a folder with nothing to convert", nothingToConvert},
		{"a conversion past a closed folder", closedFolder}, {"a file changed during a conversion", changedAfterTheRead},
		{"a conversion of one file in several spellings", twoSpellings},
		{"the memory of a conversion", heldContent, company::none}, {"large files in a folder to convert", largeFiles},
		{"an unreadable file in a folder to convert", unreadableFile},
		{"a file gone during the walk of encoding", goneDuringTheWalk}});
}
