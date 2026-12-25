// ft mv: files and folders by name, by rule, across filesystems and in a git repository.
#include "files.h"
#include "gitRepository.h"
#include "recordMode.h"
#include "testCase.h"

namespace {
	const std::string DATED = R"((\d{4})-(\d{2})-\d{2}\.csv$)";

	void oneFile(testCase& test) {
		test.write("mv/a.txt", "alpha\n");
		const programAnswer renamed = test.ft({"--relative-to", test.folder(), "mv", test.pathOf("mv/a.txt"),
			test.pathOf("mv/b.txt")}, {.folder = "/"});
		test.check("mv renames a file and says what moved", renamed.exit == 0 && !files::exists("mv/a.txt")
			&& test.read("mv/b.txt") == "alpha\n"
			&& renamed.output == "moved mv/a.txt to mv/b.txt (1 file, 6 bytes); done, no need to check\n", renamed.all());
		test.write("mv/c.txt", "gamma\n");
		const programAnswer refused = test.ft({"mv", "mv/b.txt", "mv/c.txt"});
		test.check("mv refuses to overwrite and names the file it would replace", refused.exit == 1
			&& refused.complains("mv/c.txt") && refused.complains("force") && test.read("mv/c.txt") == "gamma\n"
			&& files::isFile("mv/b.txt"), refused.errors);
		const programAnswer forced = test.ft({"mv", "--force", "mv/b.txt", "mv/c.txt"});
		test.check("mv --force replaces the file and says so", forced.exit == 0 && test.read("mv/c.txt") == "alpha\n"
			&& !files::exists("mv/b.txt") && forced.says("replaced 1 existing file: mv/c.txt"), forced.all());
	}

	void severalPaths(testCase& test) {
		test.write("mv/c.txt", "alpha\n");
		test.write("mv/d.txt", "delta\n");
		const programAnswer nowhere = test.ft({"mv", "mv/c.txt", "mv/d.txt", "mv/nowhere"});
		test.check("mv of several paths needs an existing folder as to", nowhere.exit == 1
			&& nowhere.complains("existing folder") && files::isFile("mv/c.txt"), nowhere.errors);
		test.write("mv/box/d.txt", "old\n");
		const programAnswer refused = test.ft({"mv", "mv/c.txt", "mv/d.txt", "mv/box"});
		test.check("mv of several paths refuses before moving any when one would overwrite", refused.exit == 1
			&& refused.complains("box/d.txt") && files::isFile("mv/c.txt") && files::isFile("mv/d.txt"), refused.errors);
		files::removeFile("mv/box/d.txt");
		const programAnswer moved = test.ft({"mv", "mv/c.txt", "mv/d.txt", "mv/box"});
		test.check("mv moves several paths into a folder", moved.exit == 0 && files::isFile("mv/box/c.txt")
			&& files::isFile("mv/box/d.txt")
			&& moved.output == "moved 2 paths into mv/box/ (2 files, 12 bytes): c.txt, d.txt; done, no need to check\n",
			moved.all());
	}

	void folders(testCase& test) {
		test.write("mv/box/c.txt", "alpha\n");
		test.write("mv/box/d.txt", "delta\n");
		test.makeFolder("mv/box/inner");
		const programAnswer intoItself = test.ft({"mv", "mv/box", "mv/box/inner"});
		test.check("mv refuses to move a folder into itself", intoItself.exit == 1 && intoItself.complains("into itself")
			&& files::isFolder("mv/box/inner"), intoItself.errors);
		const programAnswer moved = test.ft({"mv", "mv/box", "mv/crate"});
		test.check("mv moves a folder and counts its files and folders", moved.exit == 0 && files::isFile("mv/crate/c.txt")
			&& !files::exists("mv/box")
			&& moved.output == "moved mv/box/ to mv/crate/ (2 files, 2 folders, 12 bytes); done, no need to check\n",
			moved.all());
		const programAnswer missing = test.ft({"mv", "mv/ghost.txt", "mv/crate"});
		test.check("mv of a missing path is an error that names it", missing.exit == 1 && missing.complains("ghost.txt"),
			missing.errors);
		const programAnswer noFolder = test.ft({"mv", "mv/crate/c.txt", "mv/no/such/c.txt"});
		test.check("mv refuses a destination whose folder does not exist", noFolder.exit == 1
			&& noFolder.complains("does not exist") && files::isFile("mv/crate/c.txt"), noFolder.errors);
	}

	void tracked(testCase& test) {
		const gitRepository repository("repo");
		test.write("repo/kept.txt", "tracked\n");
		test.write("repo/loose.txt", "untracked\n");
		repository.git({"add", "kept.txt"});
		repository.commit("first");
		const programAnswer moved = test.ft({"mv", "repo/kept.txt", "repo/renamed.txt"});
		test.check("mv of a file git tracks says what makes git show a rename", moved.exit == 0
			&& moved.says("git tracks repo/kept.txt") && moved.says("staged (git add)"), moved.all());
		repository.git({"add", "kept.txt", "renamed.txt"});
		const std::string status = repository.git({"status", "--short"});
		test.check("and git shows one then", text::contains(status, "R  kept.txt -> renamed.txt"), status);
		const recordedCall record = recordedCall::of(test, {"mv", "repo/renamed.txt", "repo/again.txt"});
		test.check("a note says note once", !text::contains(record.printed, "note: note:") && !record.notes.empty()
			&& !text::startsWith(record.notes[0], "note: "), record.printed);
		const programAnswer loose = test.ft({"mv", "repo/loose.txt", "repo/loose2.txt"});
		test.check("mv of an untracked file adds no git note", loose.exit == 0 && !loose.says("git"), loose.all());
	}

	void anotherFilesystem(testCase& test) {
		const std::string shared = "/dev/shm";
		const auto there = files::status(shared);
		if(!files::isWritable(shared) || !there || there->st_dev == files::status(test.folder())->st_dev) return;
		test.write("mv/crate/c.txt", "alpha\n");
		test.makeFolder("mv/crate/inner");
		const std::string far = shared + "/ft-mv-test-" + std::to_string(::getpid());
		test.makeFolder(far);
		const programAnswer moved = test.ft({"mv", "mv/crate", far + "/crate"});
		test.check("mv across filesystems copies, then removes the original", moved.exit == 0
			&& files::isFile(far + "/crate/c.txt") && files::isFolder(far + "/crate/inner") && !files::exists("mv/crate")
			&& moved.says("another filesystem"), moved.all());
		programAnswer::of({"rm", "-rf", far});
	}

	void writeInbox(testCase& test) {
		for(const std::string& name : Strings{"invoice-2026-03-14.csv", "invoice 2026-01-22.csv", "2026-04-01-totals.csv",
			"invoice-2026-03-14.csv.part", "archive/invoice-2025-10-01.csv"}) {
			test.write("inbox/" + name, name + "\n");
		}
	}

	// mv by rule: the files of a folder whose name matches regex, each sent where to's {N} groups say.
	void byRule(testCase& test) {
		writeInbox(test);
		const programAnswer moved = test.ft({"mv", "--regex", DATED, "inbox", "ledger/{1}/{2}/"});
		test.check("mv with regex moves each matching file of the folder to the path its groups fill in, creating folders",
			moved.exit == 0 && files::isFile("ledger/2026/03/invoice-2026-03-14.csv")
			&& files::isFile("ledger/2026/01/invoice 2026-01-22.csv") && files::isFile("inbox/2026-04-01-totals.csv")
			&& files::isFile("inbox/invoice-2026-03-14.csv.part"), moved.all());
		test.check("mv by rule says how many it selected and by what rule, then lists each move",
			text::startsWith(moved.output, "moved 2 paths selected in inbox/ by name matching /" + DATED + "/ (2 files, ")
			&& moved.says("\ninbox/invoice 2026-01-22.csv -> ledger/2026/01/invoice 2026-01-22.csv\n"), moved.output);
		test.check("mv by rule names a matching file in a subfolder it left, and that recursive=true takes it",
			files::isFile("inbox/archive/invoice-2025-10-01.csv") && moved.says("inbox/archive/invoice-2025-10-01.csv")
			&& moved.says("recursive=true"), moved.output);

		test.write("inbox/invoice-2026-03-14.csv", "again\n");
		const programAnswer refused = test.ft({"mv", "--recursive", "--regex", DATED, "inbox", "ledger/{1}/{2}/"});
		test.check("mv by rule refuses, moving nothing, when one destination exists", refused.exit == 1
			&& refused.complains("would overwrite") && files::isFile("inbox/archive/invoice-2025-10-01.csv")
			&& test.read("inbox/invoice-2026-03-14.csv") == "again\n", refused.errors);
	}

	void rulesRefused(testCase& test) {
		writeInbox(test);
		test.makeFolder("ledger");
		const programAnswer noGroup = test.ft({"mv", "--regex", R"((\d{4})\.csv$)", "inbox", "ledger/{2}/"});
		test.check("mv refuses a to that reads a group the regex does not capture", noGroup.exit == 1
			&& noGroup.complains("{2}") && files::isFile("inbox/archive/invoice-2025-10-01.csv"), noGroup.errors);
		const programAnswer noRegex = test.ft({"mv", "--name", "*.csv", "inbox", "out/{1}/"});
		test.check("mv refuses a to that reads a group when no regex is given", noRegex.exit == 1
			&& noRegex.complains("regex") && files::isFile("inbox/2026-04-01-totals.csv"), noRegex.errors);
		const programAnswer named = test.ft({"mv", "--name", "*.part", "inbox", "ledger"});
		test.check("mv with name moves the matching files into an existing folder under their own names", named.exit == 0
			&& files::isFile("ledger/invoice-2026-03-14.csv.part") && !files::exists("inbox/invoice-2026-03-14.csv.part"),
			named.all());
		const programAnswer nothing = test.ft({"mv", "--name", "*.zzz", "inbox", "ledger"});
		test.check("mv by a rule that matches nothing exits 2 with a sentence", nothing.exit == 2
			&& nothing.says("nothing was moved"), nothing.all());
	}

	const testGroup GROUP("unit", {{"mv of a file", oneFile}, {"mv of several paths", severalPaths},
		{"mv of a folder", folders}, {"mv of a tracked file", tracked}, {"mv to another filesystem", anotherFilesystem},
		{"mv by rule", byRule}, {"mv by a rule refused", rulesRefused}});
}
