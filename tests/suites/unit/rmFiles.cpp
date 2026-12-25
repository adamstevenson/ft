// ft rm of files that are named, and of those a rule picks in a folder.
#include "answerWords.h"
#include "files.h"
#include "testCase.h"

namespace {
	using namespace answerWords;

	void namedFiles(testCase& test) {
		test.write("doomed.txt", "bye\n");
		const programAnswer deleted = test.ft({"rm", "doomed.txt"});
		test.check("rm deletes a file", deleted.exit == 0 && !files::exists("doomed.txt"), deleted.all());
		const programAnswer missing = test.ft({"rm", "doomed.txt"});
		test.check("rm errors on a missing file", missing.exit == 1 && missing.complains("no such file"), missing.all());
		test.write("adir/kept.txt", "x");
		const programAnswer folder = test.ft({"rm", "adir"});
		test.check("rm refuses a directory that holds a file, leaving it in place", folder.exit == 1
			&& files::isFolder("adir") && folder.complains("directory"), folder.all());
		const programAnswer help = test.ft({"help", "rm"});
		test.check("rm is documented in help", help.exit == 0 && hasInAnyCase(help.output, "delete")
			&& hasInAnyCase(help.output, "directory"), help.all());
	}

	// kept.tmp is a folder, which no rule for files picks.
	void byRule(testCase& test) {
		test.makeFolder("rule/kept.tmp");
		for(const std::string name : {"a.tmp", "old copy.tmp", "report.html~", ".#index.html", "notes.tmp.md", "~draft.txt",
			"keep.txt", "sub/deeper/chunk.tmp"}) {
			test.write("rule/" + name, name + "\n");
		}
		const programAnswer named = test.ft({"rm", "--name", "*.tmp,*~,.#*", "rule"});
		const Strings left = files::names("rule").value_or(Strings());
		test.check("rm with name deletes only the files of the folder whose name matches", named.exit == 0
			&& left == Strings{"keep.txt", "kept.tmp", "notes.tmp.md", "sub", "~draft.txt"},
			named.all() + text::join(",", left));
		test.check("rm by rule says how many it deleted and by what rule, then lists each",
			text::startsWith(named.output, "deleted 4 files selected in rule/ by name *.tmp,*~,.#*; done, no need to check")
			&& named.says("\nrule/old copy.tmp\n"), named.output);
		test.check("rm by rule names a matching file in a subfolder it left, and that recursive=true takes it",
			files::isFile("rule/sub/deeper/chunk.tmp") && hasAll(named.output, {"rule/sub/deeper/chunk.tmp", "recursive=true"}),
			named.output);

		const programAnswer below = test.ft({"rm", "--recursive", "--regex", "\\.tmp$", "rule"});
		test.check("rm --recursive with regex deletes matching files below the folder too, never a folder", below.exit == 0
			&& !files::exists("rule/sub/deeper/chunk.tmp") && files::isFolder("rule/kept.tmp")
			&& files::isFile("rule/notes.tmp.md"), below.all());
		const programAnswer none = test.ft({"rm", "--name", "*.zzz", "rule"});
		test.check("rm by a rule that matches nothing exits 2 with a sentence and deletes nothing", none.exit == 2
			&& text::startsWith(none.output, "no file in ") && none.says("nothing was deleted")
			&& files::isFile("rule/keep.txt"), none.all());
	}

	const testGroup GROUP("unit", {{"rm", namedFiles}, {"rm by a rule", byRule}});
}
