// The disk as the listings show it: allocated beside apparent size, hard links counted once and named, set-id modes,
// and the folders a walk could not read.
#include "files.h"
#include "folderCalls.h"
#include "regex.h"
#include "testCase.h"

#include <unistd.h>

namespace {
	constexpr off_t SPARSE_BYTES = 64 * 1048576;

	void makeHardLink(testCase& test, const std::string& file, const std::string& name) {
		if(::link(test.pathOf(file).c_str(), test.pathOf(name).c_str()) != 0) test.stop("cannot link " + name);
	}

	void writeImages(testCase& test) {
		test.write("images/sparse/disk.img", "");
		if(::truncate("images/sparse/disk.img", SPARSE_BYTES) != 0) test.stop("cannot make a sparse file");
		// Random, as a file system may compress what it can.
		test.write("images/dense/data.bin", programAnswer::of({"head", "-c", "1500000", "/dev/urandom"}).output);
	}

	void sizeOfOne(testCase& test) {
		writeImages(test);
		const programAnswer sparse = test.ft({"stat", "--detail", "images/sparse/disk.img"});
		test.check("stat says a sparse file is sparse, with its size on disk", sparse.exit == 0
			&& sparse.says("a file of 67108864 bytes (64MB), sparse, binary")
			&& regex::matches(R"(~^on disk\s+\d[\d,]* bytes \(\d+(B|KB)\); sparse~m)", sparse.output), sparse.all());
		const programAnswer dense = test.ft({"stat", "--detail", "images/dense/data.bin"});
		test.check("stat leaves out the on-disk line where it matches the size", dense.exit == 0 && !dense.says("on disk"),
			dense.output);
		const programAnswer found = test.ft({"find", "images"});
		test.check("find marks a sparse file", found.says("disk.img  (sparse, ") && !found.says("data.bin  (sparse"),
			found.output);
		const programAnswer listed = test.ft({"ls", "-r", "images"});
		test.check("ls marks a sparse file", listed.says("disk.img  (sparse, "), listed.output);
	}

	void rankings(testCase& test) {
		writeImages(test);
		const Json schema = test.ft({"schema", "du"}).json();
		test.same("du by lists its values as an enum, so the ft_pipe signature list shows them",
			schema["inputSchema"]["properties"]["by"]["enum"], Json(Strings{"apparent", "disk"}));
		const programAnswer apparent = test.ft({"du", "images"});
		test.check("du keeps ranking by apparent size and shows the disk size where it differs", apparent.exit == 0
			&& regex::matches(R"(~67108864\s+\d+%\s+1 file\s+\S*sparse/  \(\d+ bytes on disk\)\n)"
				R"(\s+\d+\s+\d+%\s+1 file\s+\S*dense/\n~)",
				apparent.output), apparent.all());
		test.check("du notes that the disk would rank another entry first",
			apparent.says("note: ranked by space on disk, dense/ comes first"), apparent.output);
		const programAnswer disk = test.ft({"du", "--by", "disk", "images"});
		test.check("du by disk ranks the dense file first", disk.exit == 0
			&& regex::matches(R"(~largest entries:\n\s+\d+\s+\d+%\s+1 file\s+\S*dense/\n~)", disk.output)
			&& !disk.says("ranked by space on disk"), disk.all());
	}

	void sameFile(testCase& test) {
		test.write("here/a", "one");
		test.write("here/b", "two");
		test.makeFolder("sib");
		makeHardLink(test, "here/a", "here/c");
		const std::string counted = "2 regular files (3 names: 1 file has 2 names), 6 bytes";
		const programAnswer found = test.ft({"find", "here"});
		test.check("find counts names and distinct files apart", text::startsWith(found.output, counted), found.output);
		const programAnswer listed = test.ft({"ls", "here"});
		test.check("ls totals count names and distinct files apart", text::startsWith(listed.output, counted), listed.output);

		const programAnswer both = test.ft({"find", "--samefile", "here/a", "."});
		test.check("find samefile lists the names of one file", both.exit == 0 && both.says("here/c") && !both.says("here/b"),
			both.all());
		test.check("find samefile says when it found every name of the file",
			regex::matches(R"(~\A[^\n]*; all 2 names of the file are in the folders searched\n~)", both.output), both.output);
		makeHardLink(test, "here/a", "sib/d");
		const programAnswer some = test.ft({"find", "--samefile", "here/a", "here"});
		test.check("find samefile says how many names lie outside the folders searched", regex::matches(
			R"(~\A[^\n]*; 2 of the file's 3 names are in the folders searched, the other 1 outside)"
			R"( them or in one skipped or unreadable\n~)",
			some.output), some.output);
		const programAnswer named = test.ft({"find", "--samefile", "here/a", "--name", "c", "."});
		test.check("find samefile counts the names another criterion left out",
			regex::matches(R"(~\A1 file[^\n]*; all 3 names of the file are in the folders searched\n~)", named.output),
			named.output);
		test.makeFolder("empty");
		const programAnswer none = test.ft({"find", "--samefile", "here/a", "empty"});
		test.check("find samefile that found no name says they are elsewhere", none.exit == 2
			&& none.says("; none of the file's names (3) is in the folders searched, unless in one skipped or unreadable\n"),
			none.output);
		const programAnswer folder = test.ft({"find", "--samefile", "here", "."});
		test.check("find samefile of a folder says nothing of hard-linked names",
			folder.exit == 0 && !folder.says("of the file"), folder.all());
	}

	void otherFilesBesideOne(testCase& test) {
		test.write("dated/report-2024.csv", "one");
		test.write("dated/other-2023.csv", "another");
		for(const std::string name : {"dated/report-2025.csv", "dated/copy-2026.csv"}) {
			makeHardLink(test, "dated/report-2024.csv", name);
		}
		const programAnswer found = test.ft({"find", "--samefile", "dated/report-2024.csv", "--name", "report*",
			"dated"});
		test.answers("find samefile tells which name of the file the name rule passed over", found, 0, "copy-2026.csv");
		test.check("and says nothing of another file", !found.says("other-2023.csv"), found.output);
	}

	void otherNames(testCase& test) {
		test.write("here/b", "two");
		test.write("here/x", "x");
		test.makeFolder("sib");
		makeHardLink(test, "here/x", "here/y");
		makeHardLink(test, "here/x", "sib/z");
		const programAnswer all = folderCalls::ft(test, {"stat", "--detail", "here/x"});
		test.check("stat of a hard-linked file names its other names under base", all.exit == 0 && regex::matches(
			R"(~^names\s+here/x, here/y, sib/z: all 3 names, this one included, sorted \(found under ~m)", all.output),
			all.all());
		const programAnswer some = test.ft(folderCalls::basedOn(test.pathOf("here"),
			{"stat", "--detail", test.pathOf("here/x")}));
		test.check("stat says where it looked when names lie outside base", regex::matches(
			R"(~^names\s+y \(1 of the other 2 found under .*; the rest lie outside it\)~m)", some.output), some.output);
		const programAnswer one = test.ft({"stat", "--detail", "here/b"});
		test.check("stat of a file with one name says nothing of names", one.exit == 0 && !one.says("names"), one.output);
	}

	void hardAndSymbolic(testCase& test) {
		test.write("host/a/x", "hi");
		test.write("host/a/z", "yo");
		test.makeFolder("host/b");
		makeHardLink(test, "host/a/x", "host/b/y");
		test.makeLink("../a/z", "host/b/l");
		const std::string host = test.pathOf("host");
		const std::string regular = "2 regular files (3 names: 1 file has 2 names)";
		const programAnswer listed = test.ft(folderCalls::basedOn(host, {"ls", "-r", host}));
		test.check("ls counts regular files plainly when hard links and a symlink are present", listed.exit == 0
			&& text::startsWith(listed.output, regular + ", 1 symlink not counted as files, 2 dirs, 4 bytes"), listed.all());
		const programAnswer found = test.ft(folderCalls::basedOn(host, {"find", host}));
		test.check("find counts regular files plainly when hard links and a symlink are present", found.exit == 0
			&& text::startsWith(found.output, regular + ", 2 folders, 1 symlink not counted as files, 4 bytes"), found.all());
		const programAnswer measured = test.ft(folderCalls::basedOn(host, {"du", host}));
		test.check("du counts regular files plainly when hard links and a symlink are present", measured.exit == 0
			&& text::startsWith(measured.output, "4 bytes in " + regular + " under ./"), measured.all());
		const programAnswer stat = test.ft(folderCalls::basedOn(host, {"stat", "--detail", host + "/a/x"}));
		test.check("stat names the other hard-link names relative to base, as ls does",
			stat.exit == 0 && regex::matches(R"(~^names\s+a/x, b/y: all 2 names~m)", stat.output), stat.all());
	}

	void setIdModes(testCase& test) {
		test.write("s", "", 04755);
		test.write("g", "", 02644);
		test.write("k", "", 01777);
		test.write("K", "", 01776);
		const programAnswer run = folderCalls::ft(test, {"ls", "--detail", test.folder()});
		test.check("ls detail shows setuid, setgid and sticky in the execute place, capital when execute is off",
			run.exit == 0 && regex::matches("~rwsr-xr-x 4755 .* s$~m", run.output)
			&& regex::matches("~rw-r-Sr-- 2644 .* g$~m", run.output)
			&& regex::matches("~rwxrwxrwt 1777 .* k$~m", run.output) && regex::matches("~rwxrwxrwT 1776 .* K$~m", run.output),
			run.all());
	}

	// A mode binds only a user who is not root.
	void unreadableFolders(testCase& test) {
		if(::getuid() == 0) return;
		test.write("locked/ok/a.txt", "hi");
		test.write("locked/listless/b.txt", "b");
		test.write("locked/closed/c.txt", "c");
		files::setMode("locked/listless", 0311);
		files::setMode("locked/closed", 0000);
		const programAnswer listed = test.ft({"ls", "-r", "locked"});
		test.check("ls -r lists what it can read and names the folders it could not, with their modes",
			listed.exit == 0 && listed.says("ok/a.txt") && listed.says("closed/ (mode 0000: not entered, not listed)")
			&& listed.says("listless/ (mode 0311: entered, not listed)"), listed.all());
		const programAnswer measured = test.ft({"du", "locked/closed"});
		test.check("du never says an unreadable folder holds no files",
			measured.exit == 2 && !measured.says("holds no files") && measured.says("could not read"), measured.all());
		const programAnswer found = test.ft({"find", "--name", "*.none", "locked"});
		test.check("find says its search covered only what could be read", found.exit == 2
			&& text::startsWith(found.output, "nothing that could be read under")
			&& found.says("listless/ (mode 0311: entered, not listed)"), found.all());
	}

	void foldersNotEntered(testCase& test) {
		if(::getuid() == 0) return;
		test.write("tree/keys/k.pem", "a\n");
		test.write("tree/archive/old.txt", "b\n");
		test.write("tree/etc/app.cfg", "c\n");
		files::setMode("tree/keys", 0600);
		files::setMode("tree/archive", 0311);
		const programAnswer listed = test.ft({"ls", "--recursive", "tree"});
		test.check("a recursive listing names a folder that lists but cannot be entered, and says what each mode allows",
			listed.exit == 0 && listed.says("tree/archive/ (mode 0311: entered, not listed)")
			&& listed.says("tree/keys/ (mode 0600: listed, not entered)"), listed.all());
		const programAnswer found = test.ft({"find", "--type", "f", "tree"});
		test.check("a find names the folder it could not enter too",
			found.exit == 0 && found.says("tree/keys/ (mode 0600: listed, not entered)"), found.all());
		const programAnswer stat = test.ft({"stat", "tree/keys"});
		test.check("stat of a folder that cannot be entered does not call it empty", stat.exit == 0
			&& stat.says("a folder of 1 name, whose entries cannot be looked at (listed, not entered)")
			&& !stat.says("no entries"), stat.all());
		test.makeFolder("tree/sealed", 0600);
		const programAnswer folders = test.ft({"find", "--type", "d", "tree"});
		test.check("an empty folder that cannot be entered is named too, judged by its mode",
			folders.exit == 0 && folders.says("tree/sealed/ (mode 0600: listed, not entered)"), folders.all());
	}

	const testGroup GROUP("unit", {{"disk size of a file", sizeOfOne}, {"disk size in du", rankings},
		{"hard links in find --samefile", sameFile},
		{"other files beside those of find --samefile", otherFilesBesideOne}, {"hard links in stat", otherNames},
		{"hard links beside symbolic ones", hardAndSymbolic}, {"modes with set-id bits", setIdModes},
		{"folders that cannot be read", unreadableFolders}, {"folders that cannot be entered", foldersNotEntered}});
}
