// Archives that reach outside the folder they are extracted into, or read from there, and names in conflict.
#include "editChecks.h"
#include "files.h"

using namespace editChecks;

namespace {
	// A folder beside the ones extracted into, for an archive to reach.
	void writeVictim(testCase& test) {
		test.write("victim/secret.txt", "secret\n");
	}

	std::vector<testArchives::tarMember> libraryLinks() {
		return {folder("lib/"), file("lib/a.so.1", "code\n"), softLink("lib/a.so", "a.so.1"), softLink("lib/a", "./a.so"),
			hardLink("b.so", "./lib/a.so.1")};
	}

	void throughLinks(testCase& test) {
		writeVictim(test);
		writeTar(test, "through.tar", {file("payload", "evil\n"), folder("d/"), softLink("d/././link", "../../victim"),
			hardLink("d/link/hacked.txt", "payload")});
		test.answers("an archive cannot write through a link whose name holds /./",
			extract(test, "through.tar", "through"), 1, "refused 2 unsafe entries");
		test.check("nothing is written outside the folder", !files::exists("victim/hacked.txt"));
		test.answers("list marks what extract refuses", test.ft({"archive", "list", "through.tar"}), 0,
			"extract would refuse 2 entries");

		writeTar(test, "chain.tar", {folder("d/"), softLink("d/up", ".."), softLink("out", "d/up/../victim"),
			hardLink("stolen", "out/secret.txt")});
		test.answers("an archive cannot read through a chain of links", extract(test, "chain.tar", "chain"), 1,
			"refused 2 unsafe entries");
		test.check("nothing from outside is copied in", !files::exists("chain/stolen"));

		writeTar(test, "backslash.tar", {folder("a\\b/"), softLink("out", "a\\b/../../victim")});
		test.answers("a backslash in a link target is no separator here", extract(test, "backslash.tar", "backslash"), 1,
			"refused 1 unsafe entry");

		testArchives::writeZip(test.pathOf("through.zip"),
			{{.name = "d/././link", .content = "../../victim", .mode = S_IFLNK | 0777},
				{.name = "d/link/planted", .content = "payload", .mode = S_IFLNK | 0777}});
		test.answers("nor can a zip", extract(test, "through.zip", "zipped"), 1, "refused 2 unsafe entries");
	}

	void linksInside(testCase& test) {
		writeVictim(test);
		writeTar(test, "links.tar", libraryLinks());
		test.answers("links that stay inside are extracted", extract(test, "links.tar", "links"), 0, "done");
		test.same("a hard link is the file it names", test.read("links/b.so") + test.read("links/lib/a"), "code\ncode\n");

		test.makeFolder("planted");
		test.makeLink("../victim", "planted/lib");
		test.answers("a link already there is not followed either", extract(test, "links.tar", "planted"), 1,
			"nothing was extracted");
	}

	void sparseMembers(testCase& test) {
		writeTar(test, "sparse.tar", {{.name = "holes", .content = "data\n", .kind = 'S', .mode = 0755}});
		test.answers("a sparse member is refused, not extracted wrong", extract(test, "sparse.tar", "sparse"), 1,
			"sparse file");
		writeTar(test, "paxSparse.tar", {{.name = "x", .content = "22 GNU.sparse.major=1\n", .kind = 'x', .mode = 0755},
			file("GNUSparseFile.0/holes", "data\n")});
		test.answers("nor one a pax header describes", test.ft({"archive", "list", "paxSparse.tar"}), 1, "sparse file");
	}

	// tar -r leaves the older entry of a name in place, and the last is the one that counts.
	void repeatedNames(testCase& test) {
		const testArchives::tarMember first = file("a", "A\n");
		const std::vector<std::pair<testArchives::tarMember, std::string>> earlier = {{softLink("x", "a"), "link"},
			{hardLink("x", "a"), "hard link"}};
		for(const auto& [older, words] : earlier) {
			const std::string to = std::string("again") + older.kind;
			writeTar(test, "again.tar", {first, older, file("x", "longer\n")});
			test.answers("a file that took the place of a " + words + " counts alone", extract(test, "again.tar", to), 0,
				": 2 files, 9 bytes; done");
			test.check("and is what is extracted", !files::isLink(to + "/x") && test.read(to + "/x") == "longer\n",
				test.read(to + "/x"));
		}
		writeTar(test, "older.tar", {first, hardLink("x", "a"), hardLink("y", "x"), file("a", "new\n")});
		extract(test, "older.tar", "older");
		test.same("a hard link has what its name stood for before a later entry",
			test.read("older/a") + test.read("older/x") + test.read("older/y"), "new\nA\nA\n");
		writeTar(test, "apart.tar", {first, file("x", "A\n"), file("y", "A\n"), file("a", "new\n")});
		test.answers("compare reads such an archive as extract does",
			test.ft({"archive", "compare", "older.tar", "apart.tar"}), 2, "hold the same: 3 files");

		writeTar(test, "reread.tar", {file("r", "short\n"), file("r", "much longer\n")});
		test.answers("read gives the size of the entry it reads",
			test.ft({"archive", "--member", "r", "read", "reread.tar"}), 0,
			"r in reread.tar: 12 bytes");
	}

	void namesInConflict(testCase& test) {
		writeTar(test, "inside.tar", {file("one", "1\n"), file("a", "A\n"), file("a/b", "B\n")});
		test.answers("a path below a file of the archive is refused", extract(test, "inside.tar", "inside"), 1,
			"nothing was extracted: a/b (inside a, a file the archive makes)");
		test.check("before anything is written", !files::exists("inside"));
		writeTar(test, "grown.tar", {file("a", "A\n"), folder("a/"), file("a/b", "B\n")});
		extract(test, "grown.tar", "grown");
		test.same("unless a folder took the place of the file", test.read("grown/a/b"), "B\n");

		writeTar(test, "below.tar", {file("one", "1\n"), file("a/b", "B\n")});
		test.write("there/a", "kept\n");
		test.answers("so is one below a file on disk", extract(test, "below.tar", "there"), 1,
			"cannot extract over there/a (not a folder, where the archive has one); nothing was extracted");
		test.check("before anything is written too", !files::exists("there/one"));

		test.makeFolder("release");
		test.makeLink("release", "current");
		test.answers("a link to a folder is a place to extract into", extract(test, "below.tar", "current"), 0, "done");
		test.same("and the files land in that folder", test.read("release/a/b"), "B\n");
	}

	const testGroup GROUP("edit", {{"archives that reach through links", throughLinks},
		{"links inside an archive", linksInside}, {"sparse members", sparseMembers},
		{"names an archive repeats", repeatedNames}, {"names in conflict", namesInConflict}});
}
