// Snapshots, whose paths may lead elsewhere by the time they are restored, and the folder of scratch files.
#include "editChecks.h"
#include "files.h"
#include "process.h"
#include "regex.h"
#include "testEnvironment.h"
#include "wallClock.h"

#include <map>
#include <unistd.h>

using namespace editChecks;

namespace {
	std::string snapshotsFolder() {
		return process::environmentValue("XDG_STATE_HOME") + "/ft/snapshots";
	}

	Strings snapshotNames() {
		return files::names(snapshotsFolder()).value_or(Strings{});
	}

	void partlyRestored(testCase& test) {
		test.write("saved/one.txt", "one\n");
		test.write("saved/two.txt", "two\n");
		const std::string id = saved(test, {"saved"});
		for(const std::string& action : Strings{"drop", "restore"}) {
			test.answers(action + " refuses an empty id", test.ft({"snapshot", "--id", "", action}), 1, "id");
		}
		test.write("saved/one.txt", "changed\n");
		test.answers("restore takes /", test.ft({"snapshot", "--id", id, "restore", "/"}), 0, "restored 1 of 2");

		test.write("saved/one.txt", "changed\n");
		files::removeFile("saved/two.txt");
		test.makeFolder("saved/two.txt");
		const programAnswer stopped = restore(test, id);
		test.answers("a restore that stops says what it restored", stopped, 1, "restored 1 of 2");
		test.answers("and what it did not", stopped, 1, "not restored");
	}

	void failedSave(testCase& test) {
		test.write("saved/one.txt", "one\n");
		saved(test, {"saved"});
		test.write("unreadable/\xFF.txt", "named in Latin-1\n");
		const Strings before = snapshotNames();
		test.same("a save that fails", test.ft({"snapshot", "save", "unreadable"}).exit, 1);
		test.same("leaves nothing behind", snapshotNames(), before);
	}

	// What a path reaches now need not be the file that was saved.
	void throughNewLinks(testCase& test) {
		test.write("app/conf", "v1\n");
		test.write("other/conf", "other\n");
		const std::string app = saved(test, {"app"});
		files::rename("app", "moved-app");
		test.makeLink("other", "app");
		test.answers("a file behind a new link is not the one saved", test.ft({"snapshot", "--id", app, "diff"}), 0,
			"deleted  " + test.pathOf("app/conf") + " (" + test.pathOf("app") + " is now a link)");
		test.answers("nothing is restored through a link", restore(test, app), 1,
			"is now a link to other, and nothing is restored");
		test.same("so the file behind it stays", test.read("other/conf"), "other\n");

		test.write("replaced/g", "g\n");
		const std::string single = saved(test, {"replaced/g"});
		files::rename("replaced/g", "replaced/h");
		test.makeLink("h", "replaced/g");
		test.answers("a link to the same content is no unchanged file", test.ft({"snapshot", "--id", single, "diff"}), 0,
			"deleted  " + test.pathOf("replaced/g") + " (now a symlink)");
		restore(test, single);
		test.check("and restore puts the file back", !files::isLink("replaced/g"));
	}

	void hardLinks(testCase& test) {
		test.write("named/a", "x\n");
		makeHardLink(test, "named/a", "named/b");
		const std::string id = saved(test, {"named/a"});
		// In place, as a file written anew would be apart from its other name already.
		programAnswer::ofShell("echo other > named/a");
		test.answers("restore says that a hard link is one no more", restore(test, id), 0,
			"(it had changed; no longer a hard link: 1 other name is now a file apart)");
	}

	void savedFolders(testCase& test) {
		test.write("private/inner/key", "k\n");
		files::setMode("private/inner", 0500);
		files::setMode("private", 0700);
		const std::string shut = saved(test, {"private"});
		files::setMode("private/inner", 0700);
		programAnswer::of({"rm", "-r", "private"});
		restore(test, shut);
		test.same("a folder made again has the mode it had",
			Strings{modeOf(test, "private"), modeOf(test, "private/inner"), test.read("private/inner/key")},
			Strings{"700", "500", "k\n"});

		test.write("worktree/.git", "gitdir: elsewhere\n");
		test.write("worktree/inner/.git/HEAD", "ref\n");
		test.write("worktree/inner/file", "file\n");
		const std::string worktree = saved(test, {"worktree"});
		files::removeFile("worktree/.git");
		test.answers("a file named .git is saved, a folder is not", test.ft({"snapshot", "--id", worktree, "diff"}), 0,
			"1 of 2 files changed");
	}

	void newestOfOneSecond(testCase& test) {
		bool isInOrder = true;
		for(int round = 0; round < 8; round++) {
			test.write("ordered/file", "old " + std::to_string(round) + "\n");
			saved(test, {"ordered/file"});
			test.write("ordered/file", "new " + std::to_string(round) + "\n");
			saved(test, {"ordered/file"});
			isInOrder = isInOrder && test.ft({"snapshot", "diff"}).exit == 2;
		}
		test.check("of two snapshots of one second the later is the newest", isInOrder);
	}

	void leftBySavesThatWereKilled(testCase& test) {
		const std::string left = snapshotsFolder() + "/20200101-000000-aaaa";
		const std::string filling = snapshotsFolder() + "/20200101-000000-bbbb";
		const std::map<std::string, long long> ages = {{left, 7200}, {filling, 60}};
		for(const auto& [folder, age] : ages) {
			test.makeFolder(folder + "/blobs", 0700);
			test.setTime(folder + "/blobs", wallClock::now() - age);
			test.setTime(folder, wallClock::now() - age);
		}
		test.write("ordered/file", "content\n");
		saved(test, {"ordered/file"});
		test.check("a save removes what one that was killed left, not what one may be filling",
			!files::isFolder(left) && files::isFolder(filling), text::join(" ", snapshotNames()));
	}

	std::string newScratchFolder(testCase& test, const std::string& name) {
		const programAnswer answer = test.ft({"tmp", "--folder", "--name", name});
		const std::optional<regex::match> path = regex::first("~/\\S+$~", text::trim(answer.all()));
		if(!path) test.stop("no scratch folder made: " + answer.all());
		return (*path)[0];
	}

	void scratchClean(testCase& test) {
		if(::getuid() == 0) return;
		testEnvironment::set("CLAUDE_JOB_DIR", test.pathOf("job"));
		newScratchFolder(test, "first");
		const std::string shut = newScratchFolder(test, "shut");
		const std::string last = newScratchFolder(test, "last");
		test.write(shut + "/inner/file", "x");
		files::setMode(shut + "/inner", 0);
		test.answers("clean names the folder it could not remove", test.ft({"tmp", "clean"}), 1,
			"could not remove " + shut + ": Permission denied");
		test.check("and removes the ones after it", !files::isFolder(last));
		const programAnswer again = test.ft({"tmp", "clean"});
		test.check("a clean that removes nothing begins with that",
			again.exit == 1 && again.output.starts_with("could not remove " + shut), again.all());
	}

	// What ft tmp made is known from its manifest alone.
	void scratchManifests(testCase& test) {
		testEnvironment::set("CLAUDE_JOB_DIR", test.pathOf("job"));
		const std::string manifest = "job/tmp/.ft-tmp-manifest.json";
		newScratchFolder(test, "first");
		const std::string listed = test.read(manifest);
		const auto entryCount = [](const std::string& folder) {
			return files::names(folder).value_or(Strings{}).size();
		};
		const auto refusedBy = [&](const std::string& state, const std::string& reason) {
			const std::size_t entries = entryCount("job/tmp");
			for(const std::string& action : Strings{"new", "list", "clean"}) {
				test.answers("tmp " + action + " refuses a manifest " + state, test.ft({"tmp", action}), 1, reason);
			}
			test.same("and makes nothing beside one " + state, entryCount("job/tmp"), entries);
		};
		test.write(manifest, "not JSON\n");
		refusedBy("that is no list", "holds no JSON list");
		test.same("which stays as it was", test.read(manifest), "not JSON\n");
		test.write(manifest, listed);
		if(::getuid() == 0) return;
		files::setMode(manifest, 0);
		refusedBy("it may not read", "Permission denied");
		files::setMode(manifest, 0600);
		test.answers("one that reads again still lists what was made", test.ft({"tmp", "clean"}), 0,
			"removed 1 scratch path");
	}

	void filesThatCannotBeRead(testCase& test) {
		if(::getuid() == 0) return;
		test.write("saved/a", "a\n");
		test.write("saved/b", "b\n");
		const std::string id = saved(test, {"saved"});
		files::setMode("saved/a", 0);
		const programAnswer compared = test.ft({"snapshot", "diff"});
		test.answers("a file that cannot be read is not called changed", compared, 0,
			"0 of 2 files changed since snapshot " + id);
		test.answers("but unread", compared, 0, "unread   " + test.pathOf("saved/a")
			+ " (cannot be read: Permission denied, so its content was not compared)");
		test.answers("in the list too", test.ft({"snapshot", "list"}), 0, "0 changed, 1 cannot be read");
		test.answers("and restore puts it back", restore(test, id), 0,
			"restored  " + test.pathOf("saved/a") + " (it could not be read)");
		test.same("with its bytes", test.read("saved/a"), "a\n");
	}

	void snapshotsOfOtherFolders(testCase& test) {
		test.write("here/a", "a\n");
		test.write("there/b", "b\n");
		const std::string here = saved(test, {"here"});
		saved(test, {"there"});
		const programOptions inHere = {.folder = test.pathOf("here")};
		const programAnswer listed = test.ft({"snapshot", "list"}, inHere);
		test.answers("list counts those of other folders", listed, 0, "1 snapshot of other folders not listed");
		test.answers("diff takes the newest of this one", test.ft({"snapshot", "diff"}, inHere), 2,
			"changed since snapshot " + here);
	}

	void manifestOfASave(testCase& test) {
		test.write("saved/a", "a\n");
		const std::string id = saved(test, {"saved"});
		const std::string folder = snapshotsFolder() + "/" + id;
		test.same("only its owner reads a manifest", modeOf(test, folder + "/manifest.json"), "600");
		test.same("and nothing of its writing is left", files::names(folder).value_or(Strings{}).size(), 2);
	}

	const testGroup GROUP("edit", {{"a restore of part of a snapshot", partlyRestored}, {"a save that fails", failedSave},
		{"snapshots and new links", throughNewLinks}, {"snapshots and hard links", hardLinks},
		{"folders in a snapshot", savedFolders}, {"two snapshots of one second", newestOfOneSecond},
		{"what a killed save left", leftBySavesThatWereKilled}, {"a clean of scratch folders", scratchClean},
		{"manifests of scratch files", scratchManifests}, {"files that cannot be read", filesThatCannotBeRead},
		{"snapshots of other folders", snapshotsOfOtherFolders}, {"the manifest of a save", manifestOfASave}});
}
