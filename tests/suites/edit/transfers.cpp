// mv, cp, rm and link: what they refuse to put over what, and what is left when they fail.
#include "editChecks.h"
#include "files.h"
#include "fileTree.h"

using namespace editChecks;

namespace {
	void sourcesAndDestinations(testCase& test) {
		test.write("one/same.txt", "one\n");
		test.write("two/same.txt", "two\n");
		test.makeFolder("into");
		for(const std::string& command : Strings{"mv", "cp"}) {
			test.answers(command + " refuses two sources with one name",
				test.ft({command, "one/same.txt", "two/same.txt", "into"}), 1, "would both land on into/same.txt");
		}
		test.same("both sources are left", test.read("one/same.txt") + test.read("two/same.txt"), "one\ntwo\n");

		test.write("a", "a\n");
		test.write("b", "b\n");
		test.answers("mv refuses a destination that is still to move",
			test.ft({"mv", "--force", "--pairs", "a", "b", "b", "c"}), 1, "nothing was moved");
		test.same("and leaves it as it was", test.read("b"), "b\n");

		test.makeFolder("tree/inner");
		test.makeFolder("tree/beside");
		test.answers("cp sees through .. that a folder would go into itself",
			test.ft({"cp", "--force", "tree/inner/..", "tree/beside/copy"}), 1, "into itself");
	}

	void namedPipes(testCase& test) {
		test.makeFolder("tree");
		test.makePipe("tree/pipe", 0644);
		test.answers("cp refuses a named pipe", test.ft({"cp", "tree", "treeCopy"}), 1, "named pipe");
		test.check("before it copies anything", !files::exists("treeCopy"));
		test.answers("mv renames one", test.ft({"mv", "tree/pipe", "pipe"}), 0, "moved");
		test.answers("write does not replace one", test.ft({"write", "--force", "pipe"}, {.input = "text\n"}), 1,
			"named pipe");
		test.answers("rm deletes one", test.ft({"rm", "pipe"}), 0, "deleted");
	}

	void oddNames(testCase& test) {
		test.write("two\nlines", "text\n");
		test.answers("a name with a line break is copied without an error", test.ft({"cp", "two\nlines", "oneLine"}), 0,
			"copied two\\nlines to oneLine");
		test.answers("and deleted", test.ft({"rm", "two\nlines"}), 0, "deleted");
	}

	void sameFile(testCase& test) {
		test.write("target", "target\n");
		test.makeLink("target", "alias");
		test.makeLink("alias", "aliasOfAlias");
		makeHardLink(test, "target", "twin");
		for(const std::string& command : Strings{"cp", "mv"}) {
			for(const std::string& name : Strings{"alias", "aliasOfAlias", "twin"}) {
				test.answers(command + " refuses to put " + name + " over the file it is",
					test.ft({command, "--force", name, "target"}), 1, "the same file");
			}
			test.answers(command + " refuses to put a link over one it leads through",
				test.ft({command, "--force", "aliasOfAlias", "alias"}), 1, "the same file");
		}
		test.same("the file is left", test.read("target"), "target\n");
		test.answers("cp puts a file in the place of a link to it", test.ft({"cp", "--force", "target", "alias"}), 0,
			"copied");
		test.check("the link has become a file", !files::isLink("alias"));
	}

	// A replacement that fails leaves what was there. The file size limit stands in for a full disk.
	void failedReplacements(testCase& test) {
		test.write("kept.txt", "kept\n");
		test.write("large.txt", text::repeat("0123456789\n", 40000));
		const programAnswer copied = programAnswer::of({"bash", "-c",
			"ulimit -f 100; exec \"$0\" cp --force large.txt kept.txt", builtPrograms::path("ft")});
		test.same("cp --force that runs out of room fails", copied.exit, 1);
		test.same("and leaves the file that was there", test.read("kept.txt"), "kept\n");
		test.write("kept.txt", "kept\n");
		test.same("link refuses an empty target", test.ft({"link", "--force", "--target", "", "kept.txt"}).exit, 1);
		test.same("and leaves the file in its place", test.read("kept.txt"), "kept\n");
		test.write("kept.txt", "kept\n");
		test.same("link refuses to replace a file with a link to itself",
			test.ft({"link", "--force", "--target", "kept.txt", "kept.txt"}).exit, 1);
		test.same("and the file is still there", test.read("kept.txt"), "kept\n");
		test.same("no temporary file is left", files::matching(".ft-*"), Strings{});
	}

	// A path that took in the parameter after it names no file.
	void swallowedNames(testCase& test) {
		test.write("named.txt", "a\n");
		const std::string swallowed = "new.php\",\n<parameter name=\"force\">true";
		const std::string words = "the new name 'new.php\",\\n<parameter name=\"force\">true' seems to have swallowed the "
			"parameter after it; nothing was created";
		test.answers("write refuses a new name that took in a parameter", test.ft({"write", swallowed}, {.input = "x\n"}), 1,
			words);
		test.answers("so does cp", test.ft({"cp", "named.txt", swallowed}), 1, words);
		test.answers("and mkdir", test.ft({"mkdir", swallowed}), 1, words);
		test.answers("and a link", test.ft({"link", "--target", "named.txt", swallowed}), 1, words);
		test.answers("a name is told with the dot it begins with", test.ft({"mkdir", "." + swallowed}), 1,
			"the new name '.new.php");
		test.same("none of them made anything", files::matching("new.php*"), Strings{});
		test.write("two\nlines.txt", "a\n");
		test.same("a file that has such a name is written all the same",
			test.ft({"write", "--force", "two\nlines.txt"}, {.input = "b\n"}).exit, 0);
	}

	// A folder that is a link to nowhere has no real path, and what is said to be in it is not at the root for that.
	void throughBrokenLink(testCase& test) {
		test.makeLink("nowhere", "broken");
		test.makeLink("broken/etc", "into");
		const std::string place = files::resolved(".").value_or("") + "/broken/etc";
		test.same("a path through a broken link is placed beside it", fileTree::located("broken/etc"), place);
		test.check("so a link to it is not said to lead to /etc",
			test.ft({"stat", "into"}).says("(broken: " + place + " does not exist"), test.ft({"stat", "into"}).all());
	}

	const testGroup GROUP("edit", {{"sources and destinations", sourcesAndDestinations}, {"named pipes", namedPipes},
		{"a path through a broken link", throughBrokenLink},
		{"names with a line break", oddNames}, {"a file over itself", sameFile},
		{"replacements that fail", failedReplacements}, {"names that took in a parameter", swallowedNames}});
}
