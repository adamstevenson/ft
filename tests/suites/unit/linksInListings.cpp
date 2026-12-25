// Symbolic links in every tool that lists, counts or walks: which entries are links, where they point and which are
// broken, without a second call.
#include "files.h"
#include "folderCalls.h"
#include "hash.h"
#include "regex.h"
#include "testCase.h"

namespace {
	const std::string STAMP = R"(\d{4}-\d\d-\d\d \d\d:\d\d)";
	const std::string ALL_LINKS = "t/abslink, t/broken, t/dirlink, t/filelink, t/loop1, t/loop2";

	// A file link and a folder link, both relative, an absolute link, a broken one and a loop.
	void writeTree(testCase& test) {
		test.write("t/a.txt", "hello\n");
		test.write("t/sub/b.txt", "hello world\n");
		test.makeLink("a.txt", "t/filelink");
		test.makeLink("sub", "t/dirlink");
		test.makeLink("missing.txt", "t/broken");
		test.makeLink("loop2", "t/loop1");
		test.makeLink("loop1", "t/loop2");
		test.makeLink(test.pathOf("t/a.txt"), "t/abslink");
	}

	void inLs(testCase& test) {
		writeTree(test);
		const programAnswer run = test.ft({"ls", "t"});
		const std::string& out = run.output;
		const std::string dated = "  " + STAMP + "  ";
		test.check("ls counts links apart from files and folders, broken and looping ones named", text::startsWith(out,
			"1 regular file, 6 symlinks (1 broken, 2 looping) not counted as files, 1 dir, 6 bytes\n"), run.all());
		test.check("ls shows where a file link points, with its target size",
			regex::matches("~^       6" + dated + R"(t/filelink -> a\.txt$~m)", out), out);
		test.check("ls lists a folder link as a link, not as a folder",
			regex::matches("~^       -" + dated + "t/dirlink -> sub$~m", out) && !run.says("t/dirlink/"), out);
		test.check("ls marks a broken link and a loop",
			regex::matches("~^       -" + dated + R"(t/broken -> missing\.txt \(broken\)$~m)", out)
			&& regex::matches(R"(~  t/loop1 -> loop2 \(loop\)$~m)", out), out);
		test.check("ls shows an absolute target as written", run.says("t/abslink -> " + test.pathOf("t/a.txt") + "\n"), out);
		test.check("ls leaves a plain file and folder row as it was",
			regex::matches("~^       6" + dated + R"(t/a\.txt$~m)", out)
			&& regex::matches("~^       -" + dated + "t/sub/$~m", out), out);

		const programAnswer deep = test.ft({"ls", "-r", "t"});
		test.check("ls -r lists links but walks no linked folder, and says so", text::startsWith(deep.output,
			"2 regular files, 6 symlinks (1 broken, 2 looping) not counted as files, 1 dir") && !deep.says("t/dirlink/b.txt")
			&& deep.says("t/sub/b.txt")
			&& deep.says("note: did not walk 1 linked folder: t/dirlink; list it by name to see inside\n"), deep.all());
		const programAnswer named = test.ft({"ls", "t/dirlink"});
		test.check("ls of a folder link by name lists what it leads to", named.says("t/dirlink/b.txt"), named.all());
		const programAnswer detailed = test.ft({"ls", "--detail", "t"});
		test.same("ls --detail shows each link target once", text::countOf(detailed.output, "-> a.txt"), 1);
	}

	void inLsRecords(testCase& test) {
		writeTree(test);
		const programAnswer run = folderCalls::ft(test, {"--records", "ls", test.pathOf("t")});
		const Json record = run.json();
		const std::string data = record["data"].text();
		test.check("ls --records data carries a link target in its path field only, other rows as they were",
			regex::matches(R"(~^t/a\.txt\t6\t\S+$~m)", data) && regex::matches(R"(~^t/filelink -> a\.txt\t6\t\S+$~m)", data)
			&& regex::matches(R"(~^t/dirlink -> sub\t-\t\S+$~m)", data)
			&& regex::matches(R"(~^t/broken -> missing\.txt\t-\t\S+$~m)", data)
			&& regex::matches(R"(~^t/sub/\t-\t\S+$~m)", data), data);
		const Strings files = record["files"].texts();
		test.check("ls names no broken link as a file to read", !text::isOneOf(test.pathOf("t/broken"), files)
			&& text::isOneOf(test.pathOf("t/filelink"), files), run.output);
	}

	void inFind(testCase& test) {
		writeTree(test);
		const programAnswer run = test.ft({"find", "t"});
		test.check("find counts links apart, broken and looping ones named", text::startsWith(run.output,
			"2 regular files, 1 folder, 6 symlinks (1 broken, 2 looping) not counted as files, 18 bytes"), run.all());
		test.check("find shows where each link points, without a size of its own",
			regex::matches("~^       -  " + STAMP + R"(  t/filelink -> a\.txt$~m)", run.output)
			&& regex::matches(R"(~  t/broken -> missing\.txt \(broken\)$~m)", run.output)
			&& regex::matches(R"(~  t/loop2 -> loop1 \(loop\)$~m)", run.output), run.output);
		const programAnswer recorded = test.ft({"--records", "find", "--type", "l", test.pathOf("t")});
		test.check("find --records gives a link its target and no bytes", text::contains(recorded.json()["data"].text(),
			test.pathOf("t/filelink") + " -> a.txt\t-\n"), recorded.output);
		const programAnswer sized = test.ft({"find", "--type", "l", "--size", "-1M", "t"});
		test.check("find size tests files only, never a link", sized.exit == 2, sized.all());
		const programAnswer named = test.ft({"find", "--name", "file*", "t"});
		test.check("find name tests the link name, not its target", text::startsWith(named.output,
			"0 regular files, 1 symlink not counted as files, 0 bytes"), named.all());
	}

	void inDu(testCase& test) {
		writeTree(test);
		const programAnswer run = test.ft({"du", "t"});
		test.check("du counts no link at its own or its target size",
			text::startsWith(run.output, "18 bytes in 2 regular files under t/ (1 folder)"), run.all());
		test.check("du lists the links it did not follow", run.says("note: 6 links not followed: " + ALL_LINKS), run.output);
		const programAnswer named = folderCalls::ft(test, {"du", "t/dirlink"});
		test.check("du of a folder link by name measures what it leads to, and says so",
			text::startsWith(named.output, "12 bytes in 1 file under t/sub/")
			&& named.says("note: t/dirlink is a link; measured where it leads, t/sub"), named.all());
	}

	void inHash(testCase& test) {
		writeTree(test);
		const programAnswer run = test.ft({"hash", "t"});
		test.check("hash of a folder hashes its files and reports the links it did not follow",
			text::startsWith(run.output, "all 2 files differ") && !run.says("  t/filelink")
			&& run.says("note: not hashed, 6 links: t/abslink, t/broken (broken), t/dirlink, t/filelink, t/loop1 (loop),"
				" t/loop2 (loop); follow=true hashes the files they lead to"), run.all());
		const programAnswer followed = test.ft({"hash", "--follow", "t"});
		test.check("hash --follow hashes the files links lead to, and reports the rest",
			text::startsWith(followed.output,
				"all 2 files differ; t/abslink is an alias of t/a.txt, t/filelink is an alias of t/a.txt")
			&& followed.says(hash::ofText("hello\n", "sha256") + "  t/filelink (alias of t/a.txt)")
			&& followed.says("note: not hashed, 4 links that lead to no file: t/broken (broken), t/dirlink, t/loop1 (loop),"
				" t/loop2 (loop)"), followed.all());
		const programAnswer named = test.ft({"hash", "t/filelink"});
		test.check("hash of a link by name does not follow it unless asked", named.exit == 2
			&& named.output == "no file to hash: t/filelink is a link; follow=true hashes the file it leads to\n", named.all());
	}

	void inGrep(testCase& test) {
		writeTree(test);
		const programAnswer run = test.ft({"grep", "-r", "hello", "t"});
		test.check("grep -r says how many links it skipped", text::startsWith(run.output, "2 matching lines in 2 of 2 files")
			&& run.says("note: skipped 6 symbolic links: " + ALL_LINKS + "; pass the target path to search it"), run.all());
		const programAnswer none = test.ft({"grep", "-r", "absent", "t"});
		test.check("grep -r with no match still counts the skipped links", none.exit == 2
			&& text::startsWith(none.output, "no match for absent in 2 files; skipped 6 symbolic links"), none.all());
	}

	void inStat(testCase& test) {
		writeTree(test);
		const programAnswer relative = folderCalls::ft(test, {"stat", "--detail", "t/dirlink"});
		test.check("stat names the final target kind and a relative hop", regex::matches(
			R"(~^links\s+t/dirlink -> sub \(final: t/sub, a folder; relative target, read from the link's folder\)$~m)",
			relative.output), relative.all());
		const programAnswer absolute = folderCalls::ft(test, {"stat", "--detail", "t/abslink"});
		test.check("stat says when every hop is absolute", regex::matches(
			R"(~^links\s+t/abslink -> \S+/t/a\.txt \(final: t/a\.txt, a file of 6 bytes; absolute target\)$~m)",
			absolute.output), absolute.all());

		test.write("rel/releases/r41/gateway.conf", "listen 80\n");
		test.makeFolder("rel/etc");
		test.makeLink("r41", "rel/releases/current");
		test.makeLink("../releases/current/gateway.conf", "rel/etc/gateway.conf");
		const programAnswer passing = folderCalls::ft(test, {"stat", "--detail", "rel/etc/gateway.conf"});
		test.check("stat resolves the linked folders on the way to the final path, as readlink -f does", regex::matches(
			R"(~^links\s+rel/etc/gateway\.conf -> \.\./releases/current/gateway\.conf)"
			R"( \(final: rel/releases/r41/gateway\.conf, a file~m)",
			passing.output), passing.all());
		const programAnswer link = folderCalls::ft(test, {"link", "rel/etc/gateway.conf"});
		test.check("link --path resolves the linked folders on the way to the final path too",
			link.exit == 0 && link.says("(final: rel/releases/r41/gateway.conf, "), link.all());
	}

	void inArchives(testCase& test) {
		test.write("pack/src/n.txt", "note\n");
		test.makeLink("n.txt", "pack/src/ok.link");
		test.makeLink("gone.txt", "pack/src/lost.link");
		test.makeLink("../../../outside.txt", "pack/src/away.link");
		test.ft({"archive", "create", "pack/links.tar", "pack/src"});
		const programAnswer run = test.ft({"archive", "list", "pack/links.tar"});
		test.check("archive list says which link targets the archive does not hold",
			run.says("holds 1 file, 3 links, 1 folder")
			&& regex::matches(R"(~  src/ok\.link -> n\.txt$~m)", run.output)
			&& regex::matches(R"(~  src/lost\.link -> gone\.txt \(not in the archive\)$~m)", run.output)
			&& regex::matches(R"(~  src/away\.link -> \.\./\.\./\.\./outside\.txt \(outside the archive\)$~m)", run.output),
			run.all());
	}

	void inOtherTools(testCase& test) {
		writeTree(test);
		const programAnswer holding = folderCalls::ft(test, {"ps", "--holding", "t/filelink"});
		test.check("ps holding says a link is checked at the file it leads to", holding.exit == 2
			&& text::startsWith(holding.output, "nobody has t/filelink (a link to t/a.txt) open"), holding.all());
		const programAnswer saved = folderCalls::ft(test, {"snapshot", "save", "t"});
		test.check("snapshot save says which links it left out", saved.exit == 0 && saved.says("2 files, 18 bytes")
			&& saved.says("note: left out 6 symbolic links: " + ALL_LINKS + "; a snapshot keeps regular files only"),
			saved.all());
		const programAnswer copied = test.ft({"cp", "t/dirlink", "copied"});
		test.check("cp copies a folder link as a link and says so",
			copied.exit == 0 && files::isLink("copied") && copied.says("1 link"), copied.all());
	}

	const testGroup GROUP("unit", {{"links in ls", inLs}, {"links in the records of ls", inLsRecords},
		{"links in find", inFind}, {"links in du", inDu}, {"links in hash", inHash}, {"links in grep", inGrep},
		{"links in stat and link", inStat}, {"links in archive list", inArchives},
		{"links in ps, snapshot and cp", inOtherTools}});
}
