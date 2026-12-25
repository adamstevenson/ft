// Files written, moved, deleted and compared: all checked before anything changes, and every difference named.
#include "files.h"
#include "hash.h"
#include "regex.h"
#include "testCase.h"
#include "testEnvironment.h"
#include "wallClock.h"

namespace {
	void bulkDelete(testCase& test) {
		test.write("one.txt", "one");
		test.write("two.txt", "two");
		const programAnswer refused = test.ft({"rm", "one.txt", "gone.txt", "two.txt"});
		test.check("rm of three files with one missing deletes none and names the missing one", refused.exit == 1
			&& refused.complains("no such file: gone.txt; nothing was deleted") && files::isFile("one.txt")
			&& files::isFile("two.txt"), refused.errors);
		const programAnswer deleted = test.ft({"rm", "one.txt", "two.txt"});
		test.check("rm deletes several files in one call", deleted.exit == 0 && !files::isFile("one.txt")
			&& !files::isFile("two.txt"), deleted.all());
	}

	void bulkMoves(testCase& test) {
		test.write("r.csv", "r.csv");
		test.write("n.csv", "n.csv");
		const programAnswer refused = test.ft({"mv", "--pairs", "r.csv", "a/r.csv", "n.csv", "b/n.csv"});
		test.check("mv pairs into missing folders without parents refuses and moves nothing", refused.exit == 1
			&& refused.complains("parents=true") && files::isFile("r.csv"), refused.errors);
		const programAnswer moved = test.ft({"mv", "--parents", "--pairs", "r.csv", "a/r.csv", "n.csv", "b/n.csv"});
		test.check("mv pairs with parents creates both new folders and moves each file into its own", moved.exit == 0
			&& files::isFile("a/r.csv") && files::isFile("b/n.csv") && moved.says("created 2 folders"), moved.all());
		const programAnswer copied = test.ft({"cp", "--pairs", "a/r.csv", "r2.csv", "missing.csv", "m.csv"});
		test.check("cp pairs with a missing source copies nothing and names it", copied.exit == 1
			&& copied.complains("missing.csv") && !files::isFile("r2.csv"), copied.errors);
	}

	// Without an id, a snapshot is one of the folder the call is about.
	void snapshotsUnderBase(testCase& test) {
		const std::string project = test.newFolder();
		const std::string other = test.newFolder();
		test.write(project + "/dir/r.csv", "a,b\n1,2\n");
		const programAnswer saved = test.ft({"--relative-to", project, "snapshot", "save", project + "/dir"});
		const std::string savedId = text::split(":", text::part(saved.output, std::string("saved snapshot ").size()))[0];
		const long long savedAt = wallClock::now();
		test.write(project + "/dir/n.csv", "new\n");
		test.write(project + "/dir/r.csv", "a,b\n3,4\n");
		test.write(other + "/other.txt", "b");
		// The time of a snapshot is in whole seconds, and the other one is to be newer.
		waitFor([&]() { return wallClock::now() > savedAt; });
		test.ft({"--relative-to", other, "snapshot", "save", other + "/other.txt"});

		const programAnswer changes = test.ft({"--relative-to", project, "snapshot", "diff"});
		test.check("snapshot diff with no id picks the newest snapshot under base, not a newer one elsewhere",
			changes.exit == 0 && !savedId.empty() && changes.says("snapshot " + savedId), changes.all());
		test.check("snapshot diff states the basis of a same-size rewrite",
			regex::matches("~changed\\s+dir/r\\.csv \\(same size, content differs\\)~", changes.output), changes.output);
		test.check("snapshot diff reports a file added under a saved folder",
			regex::matches("~added\\s+dir/n\\.csv \\(new since the snapshot~", changes.output) && changes.says("1 file added"),
			changes.output);
		const programAnswer listed = test.ft({"--relative-to", project, "snapshot", "list"});
		test.check("snapshot list shows only the snapshots under base and counts the others in a note", listed.exit == 0
			&& text::startsWith(listed.output, "1 snapshot, newest first")
			&& listed.says("note: 1 snapshot of other folders not listed"), listed.output);
	}

	void hashOfLink(testCase& test) {
		test.write("a.jpg", "pixels");
		test.write("copy.jpg", "pixels");
		test.makeLink(test.pathOf("a.jpg"), "link.jpg");
		const programAnswer compared = test.ft({"hash", "--compare", "--follow", "a.jpg", "copy.jpg", "link.jpg"});
		test.check("hash compare with follow counts a link to a file in the group as an alias, not a copy", compared.exit == 0
			&& text::startsWith(compared.output, "all 2 files are identical") && compared.says("link.jpg is an alias of a.jpg"),
			compared.all());
	}

	void hashOfText(testCase& test) {
		const programAnswer answer = test.ft({"hash", "--text", "abc"});
		test.check("hash text \"abc\" gives the sha256 of the three bytes, no newline added", answer.exit == 0
			&& answer.says("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad  -\n")
			&& answer.says("3 bytes, no newline added"), answer.all());
	}

	// A manifest is checked as sha256sum -c does it, and a missing path is a row.
	void manifest(testCase& test) {
		const std::string alpha = "alpha\n";
		const std::string beta = "beta\n";
		const std::string gamma = "gamma\n";
		test.write("a.txt", alpha);
		test.write("b.bin", beta);
		test.write("c.txt", gamma);
		test.write("SHA256SUMS", hash::ofText(alpha, "sha256") + "  a.txt\n" + hash::ofText(beta, "sha256") + " *b.bin\n"
			+ hash::ofText(gamma, "md5") + "  c.txt\n" + hash::ofText(alpha, "sha1") + "  a.txt\n"
			+ std::string(64, '0') + "  c.txt\n" + hash::ofText(alpha, "sha256") + "  gone.txt\nnot a checksum line\n");
		const programAnswer checked = test.ft({"hash", "--check", "SHA256SUMS"});
		test.check("hash check gives one OK, FAILED or MISSING row per manifest line, md5 and sha1 told by length",
			checked.exit == 2 && text::startsWith(checked.output, "checked 6 files against")
				&& checked.says("4 OK, 1 FAILED, 1 MISSING")
				&& checked.says("a.txt: OK\nb.bin: OK\nc.txt: OK\na.txt: OK\nc.txt: FAILED\ngone.txt: MISSING\n")
				&& checked.says("skipped 1 line that is not a checksum line: 7"), checked.all());
		const programAnswer hashed = test.ft({"hash", "a.txt", "nope.txt", "c.txt"});
		test.check("hash of several paths with one missing hashes the rest and gives the missing one its own row",
			hashed.exit == 0 && hashed.says("1 missing:")
				&& regex::matches("~^MISSING  \\S*nope\\.txt \\(no such file\\)$~m", hashed.output)
				&& hashed.says(hash::ofText(gamma, "sha256")), hashed.all());
	}

	// A diff of folders sees modes, link targets and types, and never follows a link.
	void folderDiff(testCase& test) {
		for(const std::string side : {"left", "right"}) {
			test.write(side + "/run.sh", "echo hi\n", 0644);
			test.write(side + "/v1.txt", "same\n");
			test.write(side + "/v2.txt", "same\n");
		}
		files::setMode("right/run.sh", 0755);
		test.makeLink("v1.txt", "left/current");
		test.makeLink("v2.txt", "right/current");
		const programAnswer changed = test.ft({"diff", "left", "right"});
		test.check("folder diff of trees differing by one chmod and one link target names both", changed.exit == 0
			&& text::startsWith(changed.output, "left/ and right/: 1 mode changed, 1 link retargeted, 2 identical")
			&& regex::matches("~^  run\\.sh +rw-r--r-- 644 → rwxr-xr-x 755$~m", changed.output)
			&& regex::matches("~^  current +-> v1\\.txt, now -> v2\\.txt$~m", changed.output), changed.all());

		files::removeFile("right/current");
		test.write("right/current", "same\n");
		files::setMode("right/run.sh", 0644);
		const programAnswer replaced = test.ft({"diff", "left", "right"});
		test.check("folder diff names a link that became a file, even with the same bytes behind it", replaced.exit == 0
			&& replaced.says("1 type changed") && regex::matches("~^  current +symlink → file$~m", replaced.output),
			replaced.all());
	}

	void writtenFile(testCase& test) {
		const programAnswer written = test.ft({"write", "new.txt"}, {.input = "one\ntwo\n"});
		test.check("write says the file it wrote is current and needs no read-back", written.exit == 0
			&& written.says("created 2 line(s); the file is current as written, no need to read it back"), written.all());
	}

	void scratchFileFilled(testCase& test) {
		testEnvironment::set("CLAUDE_JOB_DIR", test.newFolder());
		const programAnswer made = test.ft({"tmp", "--name", "out.txt"});
		const std::string scratch = text::trim(
			text::part(made.output, std::string("created empty scratch file, no need to check: ").size()));
		const programAnswer filled = test.ft({"write", scratch}, {.input = "one\n"});
		test.check("write into the empty file ft tmp just made needs no force", filled.exit == 0
			&& test.read(scratch) == "one\n" && filled.says("filled the empty file with 1 line(s)"), filled.all());
		const programAnswer refused = test.ft({"write", scratch}, {.input = "two\n"});
		test.check("write into a file that holds anything still needs force", refused.exit == 1
			&& test.read(scratch) == "one\n", refused.errors);
	}

	void scratchFilesOfOthers(testCase& test) {
		const std::string job = test.newFolder();
		testEnvironment::set("CLAUDE_JOB_DIR", job);
		const programAnswer made = test.ft({"tmp"});
		const auto created = regex::first("~^created empty scratch file, no need to check: (\\S+)~", made.output);
		if(!created) test.stop("ft tmp made no file: " + made.all());
		const std::string own = (*created)[1];
		const std::string foreign = job + "/tmp/feedbeef-theirs.txt";
		test.write(foreign, "theirs");
		const std::string manifestPath = job + "/tmp/.ft-tmp-manifest.json";
		Json manifest = Json::parse(test.read(manifestPath)).value;
		manifest.push(Json::object({{"path", foreign}, {"creator", "1:0"}}));
		test.write(manifestPath, manifest.plain());
		const programAnswer cleaned = test.ft({"tmp", "clean"});
		test.check("tmp clean removes the caller's scratch file and keeps one another session made, naming it",
			cleaned.exit == 0 && !files::exists(own) && files::isFile(foreign)
				&& cleaned.says("kept 1 that other sessions made") && cleaned.says("feedbeef-theirs.txt"), cleaned.all());
	}

	void deletedFolders(testCase& test) {
		test.makeFolder("empty");
		test.write("full/keep.txt", "x");
		const programAnswer deleted = test.ft({"rm", "empty"});
		test.check("rm deletes an empty folder without recursive", deleted.exit == 0 && !files::exists("empty")
			&& deleted.says("deleted the empty folder"), deleted.all());
		const programAnswer refused = test.ft({"rm", "full"});
		test.check("rm refuses a folder that holds files", refused.exit == 1 && files::isFile("full/keep.txt")
			&& refused.complains("holds files"), refused.errors);
	}

	const testGroup GROUP("defects", {{"bulk delete", bulkDelete}, {"bulk moves", bulkMoves},
		{"snapshots under base", snapshotsUnderBase}, {"hash of a link", hashOfLink}, {"hash of a text", hashOfText},
		{"a manifest of checksums", manifest}, {"diff of folders", folderDiff}, {"a written file is current", writtenFile},
		{"an empty scratch file filled", scratchFileFilled}, {"scratch files of others", scratchFilesOfOthers},
		{"deleted folders", deletedFolders}});
}
