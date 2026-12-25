// A case-sensitive glob names the files it passed over only by letter case, and what selects them.
#include "files.h"
#include "folderCalls.h"
#include "regex.h"
#include "testCase.h"

#include <ctime>

namespace {
	const std::string RAW = "library/raw";
	const std::string IGNORED = "if case is ignored";
	// Large files, not modified for half a year.
	const Strings PHOTO_FILTERS = {"--size", "+131072", "--older", "180d", "--type", "f", RAW};

	struct caseNote {
		std::string whole;
		std::string count;
		std::string glob;
		std::string files;
		std::string selector;
	};

	// All of it empty when the answer has no such note.
	caseNote noteOf(const programAnswer& answer) {
		const auto found = regex::first(R"(~^note: (\d+) more (?:files match|file matches|entries match) (\S+) if case)"
			R"( is ignored: ([^\n]*); (\S+) selects them$~m)", answer.output);
		if(!found) return {};
		return {(*found)[0], (*found)[1], (*found)[2], (*found)[3], (*found)[4]};
	}

	void writePhotos(testCase& test) {
		const long long monthsAgo = std::time(nullptr) - 200 * 86400;
		const std::string large = "RAW" + std::string(200000, 'x');
		const std::string small = "RAW" + std::string(1000, 'x');
		for(const std::string number : {"001.CR2", "002.cr2", "003.Cr2", "004.CR2"}) {
			test.write(RAW + "/2024-alps-" + number, large);
			test.setTime(RAW + "/2024-alps-" + number, monthsAgo);
		}
		for(const std::string name : {"small.CR2", "notes.txt"}) {
			test.write(RAW + "/" + name, small);
			test.setTime(RAW + "/" + name, monthsAgo);
		}
		test.write(RAW + "/new.CR2", large);
		test.makeFolder(RAW + "/sub.CR2");
	}

	programAnswer findPhotos(testCase& test, const Strings& names) {
		Strings arguments = {"find"};
		arguments.insert(arguments.end(), names.begin(), names.end());
		arguments.insert(arguments.end(), PHOTO_FILTERS.begin(), PHOTO_FILTERS.end());
		return folderCalls::ft(test, arguments);
	}

	void besideOtherFilters(testCase& test) {
		writePhotos(test);
		const programAnswer named = findPhotos(test, {"--name", "*.cr2"});
		const caseNote note = noteOf(named);
		test.check("find name *.cr2 notes the .CR2 files that pass every other filter, with the iname that selects them",
			named.exit == 0 && text::startsWith(named.output, "1 file") && note.count == "3" && note.glob == "*.cr2"
			&& note.selector == R"(iname="*.cr2")" && text::contains(note.files, "library/raw/2024-alps-003.Cr2")
			&& !text::contains(note.files, "small") && !text::contains(note.files, "new.CR2")
			&& !text::contains(note.files, "sub.CR2"), named.all());
		const programAnswer any = findPhotos(test, {"--iname", "*.cr2"});
		test.check("find iname *.cr2 finds all 4 and has no case note", any.exit == 0
			&& text::startsWith(any.output, "4 files") && !any.says(IGNORED), any.all());
		const programAnswer both = findPhotos(test, {"--name", "*.cr2", "--iname", "*.cr2"});
		test.check("find with name and iname, which must both match, offers the name in any case", both.exit == 0
			&& text::startsWith(both.output, "1 file") && noteOf(both).count == "3"
			&& noteOf(both).selector == R"(name="*.[cC][rR]2")", both.all());
	}

	void inFind(testCase& test) {
		writePhotos(test);
		const programAnswer texts = test.ft({"find", "--name", "*.txt", RAW});
		test.check("find has no case note when nothing more matches in any case", texts.exit == 0 && !texts.says(IGNORED),
			texts.all());
		const programAnswer pieces = test.ft({"find", "--name", "*.txt|*.cR2", RAW});
		const caseNote note = noteOf(pieces);
		test.check("find says once that a piece matched only in another case, not that it matched nothing", pieces.exit == 0
			&& !pieces.says("matched nothing") && note.count == "7" && text::contains(note.whole, "entries match *.cR2")
			&& text::contains(note.files, "and 2 more") && note.selector == R"(iname="*.txt,*.cR2")", pieces.all());
		const programAnswer none = folderCalls::ft(test, {"find", "--name", "*.cr2", "--newer", "1d", "--type", "f", RAW});
		test.check("find that found nothing gives the case words in its one sentence", none.exit == 2 && regex::matches(
			R"(~; 1 more file matches \*\.cr2 if case is ignored: library/raw/new\.CR2; iname="\*\.cr2" selects them\s*\z~)",
			none.output) && text::countOf(text::trim(none.output), "\n") == 0, none.all());
	}

	void inIncludes(testCase& test) {
		writePhotos(test);
		const programAnswer measured = folderCalls::ft(test, {"du", "--name", "*.cr2", "--size", "+131072", RAW});
		test.check("du notes the files its name passed over by case", measured.exit == 0 && noteOf(measured).count == "4"
			&& noteOf(measured).selector == R"(iname="*.cr2")", measured.all());
		const programAnswer searched = folderCalls::ft(test, {"grep", "-r", "-c", "--include", "*.cr2", "RAW", RAW});
		test.check("grep include notes the files it passed over by case, with the include that selects them",
			searched.exit == 0 && noteOf(searched).count == "5" && noteOf(searched).glob == "*.cr2"
			&& noteOf(searched).selector == R"(include="*.[cC][rR]2")", searched.all());
		const programAnswer listed = folderCalls::ft(test, {"ls", "--include", "*.cr2", RAW});
		test.check("ls include notes the files it passed over by case", listed.exit == 0 && noteOf(listed).count == "5"
			&& noteOf(listed).selector == R"(include="*.[cC][rR]2")", listed.all());
		const programAnswer covered = test.ft({"ls", "--include", "*.CR2,*.cr2,*.Cr2", RAW});
		test.check("ls has no case note when the globs already cover every case present",
			covered.exit == 0 && !covered.says(IGNORED), covered.all());
	}

	void inPathGlobs(testCase& test) {
		writePhotos(test);
		const std::string glob = RAW + "/*.cr2";
		const programAnswer searched = folderCalls::ft(test, {"grep", "-c", "RAW", glob});
		test.check("grep notes the files a path glob passed over by case", searched.exit == 0 && noteOf(searched).count == "5"
			&& noteOf(searched).glob == glob && noteOf(searched).selector == R"(files=["library/raw/*.[cC][rR]2"])",
			searched.all());
		const programAnswer tallied = folderCalls::ft(test, {"tally", "--pattern", "^(R)", glob});
		test.check("tally notes the files a path glob passed over by case", tallied.exit == 0 && noteOf(tallied).count == "5",
			tallied.all());
		const programAnswer hashed = folderCalls::ft(test, {"hash", glob});
		test.check("hash notes the files a path glob passed over by case", hashed.exit == 0 && noteOf(hashed).count == "5"
			&& text::startsWith(noteOf(hashed).selector, "files=["), hashed.all());
	}

	void inRm(testCase& test) {
		for(const std::string name : {"a.tmp", "B.TMP", "c.Tmp", "keep.txt", "deeper/D.TMP"}) test.write(name, "x");
		const programAnswer run = folderCalls::ft(test, {"rm", "--name", "*.tmp", test.folder()});
		const caseNote note = noteOf(run);
		test.check("rm by name notes the files in its folder it passed over by case, not those below", run.exit == 0
			&& !files::exists("a.tmp") && files::exists("B.TMP") && note.count == "2" && note.files == "B.TMP, c.Tmp"
			&& note.selector == R"(name="*.[tT][mM][pP]")", run.all());
	}

	const testGroup GROUP("unit", {{"letter case of a name beside other filters", besideOtherFilters},
		{"letter case of a name in find", inFind}, {"letter case of included names", inIncludes},
		{"letter case in path globs", inPathGlobs}, {"letter case of a name in rm", inRm}});
}
