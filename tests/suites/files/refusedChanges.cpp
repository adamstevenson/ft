// What a command that changes files refuses: a rule that names nothing, a place taken meanwhile, a link to itself, an
// empty name.
#include "fail.h"
#include "files.h"
#include "freePlace.h"
#include "testCase.h"
#include "transferJob.h"

namespace {
	void emptyRules(testCase& test) {
		const std::vector<Strings> rules = {{"--name", ""}, {"--name", ","}, {"--name", " "}, {"--regex", ""},
			{"--name", "", "--regex", "a"}, {"--name", "*", "--regex", ""}};
		test.write("d/a.txt", "a\n");
		test.write("d/sub/b.txt", "b\n");
		test.makeFolder("other");
		for(const Strings& rule : rules) {
			const std::string shown = text::join(" ", rule);
			Strings removal = {"rm", "--recursive"};
			removal.insert(removal.end(), rule.begin(), rule.end());
			removal.push_back("d");
			const programAnswer removed = test.ft(removal);
			test.check("rm refuses the rule '" + shown + "' that names nothing", removed.exit == 1
				&& removed.complains("nothing was selected") && files::isFile("d/a.txt")
				&& files::isFile("d/sub/b.txt"), removed.all());
			Strings transfer = {"mv"};
			transfer.insert(transfer.end(), rule.begin(), rule.end());
			transfer.insert(transfer.end(), {"d", "other"});
			const programAnswer moved = test.ft(transfer);
			test.check("mv refuses the rule '" + shown + "' that names nothing", moved.exit == 1
				&& moved.complains("nothing was selected") && files::isFile("d/a.txt"), moved.all());
		}
	}

	const transferVerb MOVE = {"move", "moved", false};
	const transferVerb COPY = {"copy", "copied", true};

	// A file appears at the destination after the job has looked.
	void placeTakenMeanwhile(testCase& test) {
		test.write("x", "x\n");
		transferJob move = transferJob::planPairs({{"x", "dest"}}, MOVE, false);
		move.refuseOverwrites();
		transferJob copy = transferJob::planPairs({{"x", "dest"}}, COPY, false);
		copy.refuseOverwrites();
		transferJob forced = transferJob::planPairs({{"x", "dest"}}, MOVE, false);
		test.write("dest", "y\n");

		const std::optional<ftError> moveRefused = failureOf([&]() { move.moveAll(); });
		test.check("mv without force refuses a place that was taken after its check", moveRefused
			&& text::contains(moveRefused->message, "would overwrite dest") && test.read("dest") == "y\n"
			&& test.read("x") == "x\n", test.read("dest"));
		const std::optional<ftError> copyRefused = failureOf([&]() { copy.copyAll(); });
		test.check("cp without force refuses it as well", copyRefused && test.read("dest") == "y\n", test.read("dest"));
		const Strings left = files::names(".").value_or(Strings());
		test.check("neither leaves a file of its own behind", left == Strings{"dest", "x"}, text::join(", ", left));
		const std::optional<ftError> failed = failureOf([&]() { forced.moveAll(); });
		test.check("mv with force replaces it", !failed && test.read("dest") == "x\n" && !files::exists("x"));
	}

	// As on a filesystem that cannot look and rename in one step.
	void placesTakenInSteps(testCase& test) {
		test.write("x", "x\n");
		test.write("y", "y\n");
		test.makeLink("y", "link");
		test.write("folder/z", "z\n");
		test.check("a file goes to a free place", freePlace::takeInSteps("x", "x2") && test.read("x2") == "x\n"
			&& !files::exists("x"));
		test.check("a link goes there as the link it is", freePlace::takeInSteps("link", "link2")
			&& files::linkTarget("link2").value_or("") == "y" && !files::isLink("link"));
		test.check("a folder goes there", freePlace::takeInSteps("folder", "folder2")
			&& test.read("folder2/z") == "z\n");
		test.check("nothing goes to a place that is taken", !freePlace::takeInSteps("x2", "y")
			&& test.read("y") == "y\n" && test.read("x2") == "x\n" && files::lastProblem() == "File exists", files::lastProblem());
		test.makeFolder("empty");
		test.check("a folder does not replace an empty one", !freePlace::takeInSteps("folder2", "empty")
			&& files::isFile("folder2/z"));
	}

	void linksToThemselves(testCase& test) {
		const programAnswer self = test.ft({"link", "--target", "self", "self"});
		test.check("link refuses a link to its own place where nothing is yet", self.exit == 1
			&& self.complains("self leads to self itself") && !files::isLink("self"), self.all());
		test.ft({"link", "--target", "two", "one"});
		const programAnswer pair = test.ft({"link", "--target", "one", "two"});
		test.check("link refuses one that comes back to itself through another", pair.exit == 1
			&& pair.complains("one leads to two itself") && !files::isLink("two"), pair.all());
		test.makeFolder("folder");
		const programAnswer around = test.ft({"link", "--target", "round/x", "folder/round"});
		test.check("link calls a loop through a folder a loop", around.exit == 0 && around.says("but it is a loop")
			&& !around.says("does not exist"), around.all());
		const programAnswer missing = test.ft({"link", "--target", "later.txt", "early"});
		test.check("link still makes a link to a missing target", missing.exit == 0 && missing.says("broken")
			&& files::isLink("early"), missing.all());
	}

	void emptyFolderName(testCase& test) {
		const programAnswer refused = test.ft({"mkdir", "new", ""});
		test.check("mkdir says that a name is empty, and creates nothing", refused.exit == 1
			&& refused.complains("the folder name is empty; nothing was created") && !files::exists("new"),
			refused.all());
	}

	const testGroup GROUP("files", {
		{"rules that name nothing", emptyRules},
		{"a place taken after the check", placeTakenMeanwhile},
		{"places taken in steps", placesTakenInSteps},
		{"links to themselves", linksToThemselves},
		{"mkdir with an empty name", emptyFolderName},
	});
}
