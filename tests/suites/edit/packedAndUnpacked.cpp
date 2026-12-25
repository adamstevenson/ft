// What extract writes and what it says when it cannot, and what create is given to pack.
#include "editChecks.h"
#include "extractionFolders.h"
#include "fail.h"
#include "files.h"
#include "testEnvironment.h"

#include <unistd.h>

using namespace editChecks;

namespace {
	constexpr long long LONG_AGO = 981158400;
	const std::string LONG_NAME = std::string(300, 'n');

	// Before a member whose name or link target does not fit into its header: 'L' for the name, 'K' for the target.
	testArchives::tarMember longText(char kind, const std::string& text) {
		return {.name = "././@LongLink", .content = text + std::string(1, '\0'), .kind = kind};
	}

	long long modifiedOf(const std::string& path) {
		const std::optional<struct stat> status = files::status(path);
		if(!status) return -1;
		return static_cast<long long>(status->st_mtime);
	}

	void nestedFolders(testCase& test) {
		constexpr int LEVELS = 800;
		std::vector<testArchives::tarMember> members;
		std::string name;
		for(int level = 0; level < LEVELS; level++) {
			name += "d/";
			members.push_back(longText('L', name));
			members.push_back(folder("d/"));
		}
		writeTar(test, "deep.tar", members);
		for(const std::string& state : Strings{"new", "finished"}) {
			const programAnswer answer = test.ft({"archive", "--force", "--to", "deep", "extract", "deep.tar"});
			test.answers("800 folders, one in the other, are extracted into a " + state + " tree", answer, 0,
				"800 folders");
			test.inTime("each folder looked at once", answer, 3);
		}
		test.check("down to the last", files::isFolder("deep/" + name));
	}

	void replacedFolder(testCase& test) {
		for(const std::string& way : Strings{"a", text::repeat("d/", 20) + "a"}) {
			extractionFolders folders(test.newFolder());
			const std::string made = files::resolved(folders.made(way)).value_or("");
			test.check("a folder is made where the archive has it", text::endsWith(made, "/" + way), made);
			const bool isReplaced = files::rename(made, made + ".away") && files::makeLink(test.folder(), made);
			if(!isReplaced) test.stop("cannot replace " + made);
			std::string place;
			const std::optional<ftError> refused = failureOf([&]() { place = folders.placeOf(way + "/planted"); });
			const bool isBeside = files::write(place, "x") && files::exists(made + ".away/planted");
			test.check("a link put in its place leads nothing astray",
				(refused.has_value() || isBeside) && !files::exists("planted"), place);
		}
	}

	void incrementalBackup(testCase& test) {
		const std::string listed("Nempty\0Yfile\0\0", 14);
		writeTar(test, "backup.tar", {{.name = "inc/", .content = listed, .kind = 'D', .mode = 0755},
			{.name = "inc/empty/", .content = std::string(1, '\0'), .kind = 'D', .mode = 0700},
			file("inc/file", "x\n")});
		test.answers("the folders of an incremental backup are folders",
			test.ft({"archive", "list", "backup.tar"}), 0, "1 file, 2 folders, 2 bytes unpacked");
		extract(test, "backup.tar", "restored");
		test.same("an empty one is made, with its mode", modeOf(test, "restored/inc/empty"), "700");
	}

	void refusedBeforehand(testCase& test) {
		test.write("real/x", "x\n");
		test.makeFolder("there");
		test.makeLink("../real", "there/sub");
		writeTar(test, "through.tar", {file("first", "1\n"), hardLink("hard", "sub/x"), file("last", "2\n")});
		test.answers("a hard link to a file behind a link on disk is refused", extract(test, "through.tar", "there"), 1,
			"hard (a hard link to sub/x, through there/sub, a link already there)");
		test.check("before anything is written", !files::exists("there/first") && !files::exists("there/last"));

		writeTar(test, "long.tar", {file("first", "1\n"), longText('L', LONG_NAME), file("n", "2\n")});
		test.answers("so is a name longer than the system takes", extract(test, "long.tar", "long"), 1,
			"has a name of 300 bytes in it, and the system takes at most 255 bytes for one");
		test.check("before anything is written too", !files::exists("long"));
		test.answers("and by mkdir", test.ft({"mkdir", "made/" + LONG_NAME}), 1, "nothing was created");
		test.check("which leaves no folder behind", !files::exists("made"));

		writeTar(test, "target.tar", {longText('K', text::repeat("a/", 2500)), softLink("link", "a")});
		test.answers("a link target the system cannot store is refused", extract(test, "target.tar", "target"), 1,
			"a link to a target of 5,000 bytes, more than the system takes");
	}

	void stoppedHalfway(testCase& test) {
		testArchives::writeZip(test.pathOf("damaged.zip"),
			{{.name = "one", .content = "first\n", .isStored = true},
				{.name = "two", .content = "second\n", .isStored = true}});
		test.write("damaged.zip", text::replace("second\n", "sec0nd\n", test.read("damaged.zip")));
		test.answers("a member found damaged says what is written already", extract(test, "damaged.zip", "half"), 1,
			"stopped with 1 file, 6 bytes written into half");
	}

	void modesAndTimes(testCase& test) {
		writeTar(test, "modes.tar", {folder("a/b/", 0711), folder("a/", 0600)});
		extract(test, "modes.tar", "modes");
		test.same("a folder listed after one inside it has its mode", modeOf(test, "modes/a"), "600");
		files::setMode("modes/a", 0755);
		test.same("and so has the one inside", modeOf(test, "modes/a/b"), "711");

		const mode_t mode = 0755;
		writeTar(test, "times.tar", {{.name = "d/", .kind = '5', .mode = mode, .modified = LONG_AGO},
			{.name = "d/one", .content = "x\n", .mode = mode, .modified = LONG_AGO},
			{.name = "d/two", .kind = '1', .linkTarget = "d/one", .mode = mode, .modified = LONG_AGO}});
		extract(test, "times.tar", "times");
		test.same("a file, a hard link and a folder have the times recorded",
			Json::list({modifiedOf("times/d/one"), modifiedOf("times/d/two"), modifiedOf("times/d")}),
			Json::list({LONG_AGO, LONG_AGO, LONG_AGO}));
	}

	void unreadableNames(testCase& test) {
		const std::string key = "-----BEGIN RSA PRIVATE KEY-----\n"
			+ text::repeat("MIIEowIBAAKCAQEAxyz1234567890abcdef\n", 5) + "-----END RSA PRIVATE KEY-----\n";
		writeTar(test, "scanned/names.tar",
			{longText('L', std::string(20000, 'n')), file("n", "x\n"), file("key.pem", key)});
		test.answers("an archive with a name too long to read is refused by itself",
			test.ft({"archive", "list", "scanned/names.tar"}), 1, "ft reads names of at most 16,384 bytes");
		test.answers("and does not end a search for secrets", test.ft({"secrets", "scanned"}), 0,
			"names.tar!key.pem:1");
	}

	void nameEndingInLineBreak(testCase& test) {
		writeTar(test, "pax.tar", {{.name = "pax", .content = "11 path=b\n\n", .kind = 'x'}, file("other", "x\n")});
		extract(test, "pax.tar", "pax");
		test.check("a line break at the end of a name belongs to it", files::exists("pax/b\n"));
		test.check("and is no row of its own", !test.ft({"archive", "list", "pax.tar"}).says("b\n"));
	}

	void onePipe(testCase& test) {
		test.makePipe("pipe");
		test.answers("a pipe is not packed as one compressed file, which would wait for a writer",
			test.ft({"archive", "create", "pipe.gz", "pipe"}), 1, "pipe is a named pipe");
	}

	void manyPaths(testCase& test) {
		constexpr int FILES = 1600;
		Strings command = {"archive", "create", "many.tar.gz"};
		for(int number = 0; number < FILES; number++) {
			command.push_back(text::format("%090d", number));
			test.write(command.back(), "");
		}
		test.answers("a compressed tar takes as many paths as a plain one", test.ft(command), 0, "1600 files");
	}

	void withoutTemporaryFolder(testCase& test) {
		test.write("a", "a\n");
		const programOptions without = {.environment = testEnvironment::with({{"TMPDIR", "/nonexistent"}})};
		test.answers("a temporary folder that is missing is what is said",
			test.ft({"archive", "create", "a.tar.gz", "a"}, without), 1,
			"cannot make a temporary file for what tar says: No such file or directory");
	}

	void unreadableSource(testCase& test) {
		if(::geteuid() == 0) return;
		test.write("packed/a", "a\n");
		test.write("packed/b", "b\n");
		files::setMode("packed/b", 0);
		test.answers("a zip names the file it cannot read",
			programAnswer::of({builtPrograms::path("ft-full"), "archive", "create", "a.zip", "packed"}), 1,
			"packed/b: Permission denied");
	}

	const testGroup GROUP("edit", {{"folders nested deep in a tar", nestedFolders, company::none},
		{"a folder replaced during an extraction", replacedFolder}, {"an incremental backup", incrementalBackup},
		{"extractions refused beforehand", refusedBeforehand},
		{"an extraction stopped halfway", stoppedHalfway}, {"modes and times extracted", modesAndTimes},
		{"names too long to read", unreadableNames}, {"a name ending in a line break", nameEndingInLineBreak},
		{"a pipe to compress", onePipe},
		{"many paths into a compressed tar", manyPaths}, {"no temporary folder for tar", withoutTemporaryFolder},
		{"a zip of an unreadable file", unreadableSource}});
}
