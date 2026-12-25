// ft link: makes a symlink, shows where one leads, and lists the broken ones of a folder.
#include "files.h"
#include "recordMode.h"
#include "testCase.h"

namespace {
	void creates(testCase& test) {
		test.makeFolder("link/folder");
		test.write("link/target.txt", "target\n");
		const programAnswer made = test.ft({"--relative-to", test.folder(), "link", "--target", "target.txt",
			test.pathOf("link/l1")}, {.folder = "/"});
		test.check("link creates a symlink with the target as given and says where it resolves", made.exit == 0
			&& files::linkTarget("link/l1") == "target.txt" && made.output
				== "created link/l1 -> target.txt (a file of 7 bytes at link/target.txt); done, no need to check\n", made.all());
		const programAnswer refused = test.ft({"link", "--target", "folder", "link/l1"});
		test.check("link refuses to replace an existing path", refused.exit == 1 && refused.complains("force")
			&& files::linkTarget("link/l1") == "target.txt", refused.errors);
		const programAnswer forced = test.ft({"link", "--force", "--target", "folder", "link/l1"});
		test.check("link --force replaces a link", forced.exit == 0 && files::linkTarget("link/l1") == "folder",
			forced.all());
		const programAnswer overFolder = test.ft({"link", "--force", "--target", "target.txt", "link/folder"});
		test.check("link never replaces a folder, even with force", overFolder.exit == 1 && files::isFolder("link/folder")
			&& !files::isLink("link/folder"), overFolder.errors);
		const programAnswer broken = test.ft({"link", "--target", "../missing.txt", "link/l2"});
		test.check("link creates a link to a missing target but warns it is broken, from the link's folder", broken.exit == 0
			&& files::isLink("link/l2") && broken.says("broken") && broken.says("link/"), broken.all());
	}

	void writeLinks(testCase& test) {
		test.makeFolder("link/folder");
		test.write("link/target.txt", "target\n");
		test.makeLink("folder", "link/l1");
		test.makeLink("../missing.txt", "link/l2");
		test.makeLink("l1", "link/l3");
		test.makeLink("loop-b", "link/loop-a");
		test.makeLink("loop-a", "link/loop-b");
	}

	void leadsTo(testCase& test) {
		writeLinks(test);
		const programAnswer chain = test.ft({"--relative-to", test.folder(), "link", test.pathOf("link/l3")},
			{.folder = "/"});
		test.check("link --path shows the chain to the final target", chain.exit == 0
			&& chain.output == "link/l3 -> l1 -> folder (final: link/folder, a folder)\n", chain.all());
		const programAnswer broken = test.ft({"link", "link/l2"});
		test.check("link --path says a link is broken", broken.exit == 0 && text::startsWith(broken.output, "broken: ")
			&& broken.says("missing.txt"), broken.all());
		// The names of the two links hold the word as well, so it is looked for without them.
		const programAnswer loop = test.ft({"link", "link/loop-a"});
		test.check("link --path names a loop", loop.exit == 0
			&& text::contains(text::replace("loop-", "", loop.output), "loop"), loop.all());
		const programAnswer plain = test.ft({"link", "link/target.txt"});
		test.check("link --path on a plain file says it is no symlink, exit 2", plain.exit == 2
			&& plain.says("not a symlink"), plain.all());
	}

	void brokenOnes(testCase& test) {
		writeLinks(test);
		test.write("du/kept.txt", "kept\n");
		const programAnswer run = test.ft({"link", "--broken", "link"});
		test.check("link --broken lists the broken links under a folder with a count", run.exit == 0
			&& text::startsWith(run.output, "3 broken links under link/ (of 5 links)") && run.says("link/l2 -> ../missing.txt")
			&& !run.says("l3"), run.all());
		const programAnswer none = test.ft({"link", "--broken", "du"});
		test.check("link --broken with none answers in a sentence, exit 2", none.exit == 2
			&& text::startsWith(none.output, "no broken links"), none.all());
		const programAnswer both = test.ft({"link", "--broken", "du", "link"});
		test.check("link --broken searches every folder given", both.exit == 0
			&& text::startsWith(both.output, "3 broken links under du/, link/ (of 5 links)"), both.all());
		const recordedCall record = recordedCall::of(test, {"link", "--broken", test.pathOf("link")}, {.folder = "/"});
		test.check("link --records data is link TAB target per broken link",
			text::contains(record.data, test.pathOf("link/l2") + "\t../missing.txt\n"), record.printed);
	}

	const testGroup GROUP("unit", {{"link created", creates}, {"link followed", leadsTo}, {"link broken", brokenOnes}});
}
