// ft tmp and ft snapshot, and the words that spare a caller a check of what an edit did.
#include "files.h"
#include "folderCalls.h"
#include "process.h"
#include "regex.h"
#include "testCase.h"
#include "testEnvironment.h"

namespace {
	const std::string DONE = "; done, no need to check";

	// The path a call of ft tmp printed.
	std::string madeBy(const programAnswer& answer, const std::string& kind) {
		return text::trim(text::replace("created empty scratch " + kind + ", no need to check: ", "", answer.output));
	}

	void scratchFiles(testCase& test) {
		testEnvironment::set("CLAUDE_JOB_DIR", test.folder());
		const programAnswer file = test.ft({"tmp"});
		const std::string madeFile = madeBy(file, "file");
		test.check("tmp says the file it made needs no check",
			text::startsWith(file.output, "created empty scratch file, no need to check: /"), file.output);
		test.check("tmp makes an empty file under the job tmp dir and prints its absolute path",
			file.exit == 0 && text::startsWith(madeFile, test.folder() + "/tmp/") && files::isFile(madeFile)
			&& files::size(madeFile) == 0, file.all());
		const programAnswer folder = test.ft({"tmp", "--folder", "--name", "build"});
		const std::string madeFolder = madeBy(folder, "folder");
		test.check("tmp --folder makes a folder whose name ends with the name given",
			folder.exit == 0 && files::isFolder(madeFolder) && text::endsWith(madeFolder, "-build"), folder.all());
		const programAnswer escaping = test.ft({"tmp", "--name", "../escape"});
		test.check("tmp refuses a name with a slash", escaping.exit == 1 && escaping.complains("name"), escaping.errors);

		test.write(madeFolder + "/inner.txt", "x\n");
		test.write("tmp/other.txt", "not ft's\n");
		const programAnswer listed = test.ft({"tmp", "list"});
		test.check("tmp list shows what ft tmp made", listed.exit == 0 && text::startsWith(listed.output, "2 scratch paths")
			&& listed.says(madeFile) && !listed.says("other.txt"), listed.all());
		const programAnswer cleaned = test.ft({"tmp", "clean"});
		test.check("tmp clean removes only what ft tmp made and lists it",
			cleaned.exit == 0 && !files::exists(madeFile) && !files::exists(madeFolder) && files::isFile("tmp/other.txt")
			&& text::startsWith(cleaned.output, "removed 2 scratch paths") && cleaned.says("1 other entry"), cleaned.all());
		const programAnswer again = test.ft({"tmp", "clean"});
		test.check("tmp clean with nothing to clean exits 2 and says so", again.exit == 2 && again.says("nothing"),
			again.all());
	}

	void scratchWithoutJob(testCase& test) {
		testEnvironment::set("TMPDIR", test.folder());
		const programAnswer file = test.ft({"tmp"});
		test.check("tmp without a job dir uses the system temp dir, per user",
			file.exit == 0 && file.says(test.folder() + "/ft-"), file.all());
	}

	void doneWords(testCase& test) {
		test.write("done.txt", "a\nb\n");
		test.write("gone.txt", "x\n");
		const programAnswer replaced = test.ft({"replace", "a", "A", "done.txt"});
		test.check("replace says the edit is done and needs no check",
			replaced.exit == 0 && text::contains(replaced.all(), DONE), replaced.all());
		const programAnswer saved = test.ft({"snapshot", "save", "done.txt"});
		test.check("snapshot save says the copy is done and needs no check", saved.exit == 0 && saved.says(DONE),
			saved.all());
		const programAnswer removed = test.ft({"rm", "gone.txt"});
		test.check("rm says the delete is done and needs no check", removed.exit == 0 && removed.says("deleted" + DONE),
			removed.all());
	}

	std::string snapshotFolder(const std::string& id) {
		return process::environmentValue("XDG_STATE_HOME") + "/ft/snapshots/" + id;
	}

	void checkRestoring(testCase& test, const std::string& id) {
		const programAnswer one = test.ft({"snapshot", "--id", id, "restore", "a.txt"});
		test.check("snapshot restore of one path writes back only that file",
			one.exit == 0 && test.read("a.txt") == "one\n" && !files::exists("sub/b.txt")
			&& text::startsWith(one.output, "restored 1 of 1 file"), one.all());
		const programAnswer rest = folderCalls::ft(test, {"snapshot", "--id", id.substr(0, 12), "restore"});
		const auto restored = files::status("sub/b.txt");
		test.check("snapshot restore by id prefix writes back the deleted file with its mode and leaves the matching one",
			rest.exit == 0 && test.read("sub/b.txt") == "two\n" && restored && (restored->st_mode & 0777) == 0640
			&& regex::matches(R"(~^restored\s+sub/b\.txt \(it had been deleted\)$~m)", rest.output)
			&& regex::matches(R"(~^unchanged\s+a\.txt$~m)", rest.output), rest.all());
		const programAnswer matching = test.ft({"snapshot", "--id", id, "restore"});
		test.check("snapshot restore with everything matching exits 2", matching.exit == 2 && matching.says("already match"),
			matching.all());
	}

	void snapshots(testCase& test) {
		test.write("a.txt", "one\n");
		test.write("sub/b.txt", "two\n", 0640);
		const programAnswer saved = test.ft({"snapshot", "--label", "before", "save", "a.txt", "sub"});
		const auto named = regex::first(R"(~^saved snapshot (\S+)~)", saved.output);
		if(!named) test.stop("no snapshot was saved: " + saved.all());
		const std::string id = (*named)[1];
		test.check("snapshot save copies files aside and names the snapshot",
			saved.exit == 0 && saved.says("2 files, 8 bytes") && files::isFolder(snapshotFolder(id)), saved.all());
		const programAnswer same = test.ft({"snapshot", "diff"});
		test.check("snapshot diff with nothing changed exits 2 and says so",
			same.exit == 2 && text::startsWith(same.output, "none of the 2 files changed"), same.all());

		test.write("a.txt", "one, edited\n");
		files::removeFile("sub/b.txt");
		const programAnswer changed = folderCalls::ft(test, {"snapshot", "--id", id, "diff"});
		test.check("snapshot diff names what changed and what was deleted",
			changed.exit == 0 && text::startsWith(changed.output, "2 of 2 files changed since snapshot " + id)
			&& regex::matches(R"(~^changed\s+a\.txt \(size changed, 4 bytes -> 12 bytes\)$~m)", changed.output)
			&& regex::matches(R"(~^deleted\s+sub/b\.txt$~m)", changed.output), changed.all());
		const programAnswer listed = test.ft({"snapshot", "list"});
		test.check("snapshot list shows each snapshot, its label and how many files changed",
			listed.exit == 0 && listed.says(id) && listed.says("\"before\"") && listed.says("2 changed"), listed.all());
		checkRestoring(test, id);

		const programAnswer dropped = test.ft({"snapshot", "--id", id, "drop"});
		test.check("snapshot drop removes it", dropped.exit == 0 && text::startsWith(dropped.output, "dropped snapshot " + id)
			&& !files::isFolder(snapshotFolder(id)), dropped.all());
		const programAnswer none = test.ft({"snapshot", "list"});
		test.check("snapshot list with none exits 2", none.exit == 2 && text::startsWith(none.output, "no snapshots"),
			none.all());
	}

	void refusedSnapshots(testCase& test) {
		const programAnswer unnamed = test.ft({"snapshot", "restore"});
		test.check("snapshot restore needs an id", unnamed.exit == 1 && unnamed.complains("id"), unnamed.errors);
		test.write("kept.txt", "x\n");
		test.ft({"snapshot", "save", "kept.txt"});
		const programAnswer unknown = test.ft({"snapshot", "--id", "nosuch", "diff"});
		test.check("snapshot refuses an unknown id and names it", unknown.exit == 1 && unknown.complains("nosuch"),
			unknown.errors);
		const programAnswer missing = test.ft({"snapshot", "save", "ghost.txt"});
		test.check("snapshot save of a missing path is an error", missing.exit == 1 && missing.complains("ghost.txt"),
			missing.errors);
	}

	const testGroup GROUP("unit", {{"tmp in a job's folder", scratchFiles}, {"tmp without a job", scratchWithoutJob},
		{"tmp, replace and rm say they are done", doneWords}, {"snapshot from save to drop", snapshots},
		{"snapshot that is refused", refusedSnapshots}});
}
