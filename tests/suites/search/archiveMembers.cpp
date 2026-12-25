// The members of archives, and of archives inside archives, by the names a caller gives them.
#include "files.h"
#include "searchChecks.h"
#include "testArchives.h"

namespace {
	void writeOuter(testCase& test) {
		test.write("pack/docs/guide.txt", "read me\n");
		test.ft({"archive", "create", "inner.tar.gz", "pack"});
		test.write("outer/note.txt", "x\n");
		files::rename("inner.tar.gz", "outer/inner.tar.gz");
		test.ft({"archive", "create", "outer.tar", "outer"});
	}

	void insideAnother(testCase& test) {
		writeOuter(test);
		test.answers("a member asked for by the end of its path is read, its whole name said",
			test.ft({"archive", "--member", "inner.tar.gz/guide.txt", "read", "outer.tar"}), 0,
			"pack/docs/guide.txt in outer.tar → outer/inner.tar.gz: 8 bytes, 1 line, read without extracting"
			" (the one entry found for inner.tar.gz/guide.txt)\n1:read me\n");
		test.answers("one that is not there is answered with the member to pass",
			test.ft({"archive", "--member", "outer/inner.tar.gz/other/guide.txt", "read", "outer.tar"}), 1,
			"holds no file named other/guide.txt; it holds member=\"outer/inner.tar.gz/pack/docs/guide.txt\"");
		test.answers("a list says how an archive inside is named", test.ft({"archive", "list", "outer.tar"}), 0,
			"note: outer/inner.tar.gz is an archive itself: member=\"outer/inner.tar.gz\" lists it, "
			"member=\"outer/inner.tar.gz/<name>\" reads a file in it");
		const std::string held = "outer.tar → outer/inner.tar.gz holds 1 file";
		test.answers("an archive is found by the name a reply gives it",
			test.ft({"archive", "list", "outer.tar → outer/inner.tar.gz"}), 0, held);
		test.answers("an archive named through another is read inside it",
			test.ft({"archive", "list", "outer.tar/outer/inner.tar.gz"}), 0, held);
	}

	void severalFiles(testCase& test) {
		test.write("twins/a/read.txt", "a\n");
		test.write("twins/b/read.txt", "b\n");
		test.ft({"archive", "create", "twins.tar", "twins/a", "twins/b"});
		test.answers("the end of two members names neither",
			test.ft({"archive", "--member", "read.txt", "read", "twins.tar"}), 1,
			"; it holds member=\"a/read.txt\", member=\"b/read.txt\"");
		test.answers("a member that is an archive of several files is listed", test.ft({"archive", "read", "twins.tar"}), 0,
			"twins.tar holds 2 files");
		test.answers("and the call that reads one of them is given", test.ft({"archive", "read", "twins.tar"}), 0,
			"member=\"a/read.txt\" reads one");
		test.ft({"archive", "create", "wrapped.tar", "twins.tar"});
		test.answers("an archive whose one file is an archive is listed too", test.ft({"archive", "read", "wrapped.tar"}), 0,
			"wrapped.tar holds 1 file");
	}

	void oddMembers(testCase& test) {
		test.write("plain.log.gz", testArchives::gzip("one\ntwo\n"));
		test.answers("a plain .gz is read with no member", test.ft({"archive", "read", "plain.log.gz"}), 0, "2:two");
		testArchives::writeZip(test.pathOf("longLink.zip"),
			{{.name = "link", .content = text::repeat("a", 5000000), .mode = S_IFLNK | 0777}});
		test.answers("a link to a path longer than any can be", test.ft({"archive", "list", "longLink.zip"}), 1,
			"link in the zip is a link to a path longer than any can be");
	}

	void deletedByName(testCase& test) {
		for(const std::string& name : Strings{"a.tmp", "b.tmp", "notes.tmp.md", "c.bak", "d.bak"}) {
			test.write("taken/" + name, "x");
		}
		const programAnswer unlike = test.ft({"rm", "taken/a.tmp", "taken/b.tmp", "taken/notes.tmp.md"});
		test.answers("a delete names first the one file unlike the others", unlike, 0,
			"notes.tmp.md only holds .tmp, where the other 2 end in it; deleted 3 files: ");
		test.check("and does not call itself final", !text::contains(unlike.all(), "no need to check"), unlike.all());
		test.answers("a delete of files alike is final", test.ft({"rm", "taken/c.bak", "taken/d.bak"}), 0,
			"; done, no need to check");
	}

	const testGroup GROUP("search", {{"members of an archive inside another", insideAnother},
		{"archives of several files", severalFiles}, {"a plain gz and a link too long", oddMembers},
		{"files deleted by name", deletedByName}});
}
