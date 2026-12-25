// What ft cp keeps and names for a later comparison, and what ft mv says when its files would share one destination.
#include "files.h"
#include "folderCalls.h"
#include "testCase.h"

namespace {
	constexpr long long COPIED_TIME = 1761955200;

	// As cp -a keeps them.
	void copiedFolder(testCase& test) {
		test.write("data/rates.csv", "EUR,1.0842\n");
		test.setTime("data/rates.csv", COPIED_TIME);
		test.setTime("data", COPIED_TIME);
		const programAnswer copied = folderCalls::ft(test, {"cp", "data", "before"});
		test.check("a copied folder and its files keep their modified times", copied.exit == 0
			&& files::modified("before/rates.csv") == COPIED_TIME && files::modified("before") == COPIED_TIME, copied.all());
		test.check("a copied folder names ft_diff for telling later which files changed by their bytes", copied.says(
			R"(note: to tell later which files under data changed, ft_diff file="before" against="data")"), copied.all());
		const programAnswer moved = folderCalls::ft(test, {"mv", "before", "moved"});
		test.check("a move gets no comparison note", moved.exit == 0 && !moved.says("ft_diff"), moved.all());
	}

	void sharedDestination(testCase& test) {
		test.write("a.csv", "a");
		test.write("b.csv", "b");
		const programAnswer run = folderCalls::ft(test, {"mv", "--name", "*.csv", "--parents", test.folder(),
			test.pathOf("archive")});
		test.check("mv whose files would share one destination says how to keep each name", run.exit != 0
			&& run.complains("would both land on archive; nothing was moved; to keep each name, end to with / (archive/)")
			&& files::exists("a.csv"), run.errors);
	}

	const testGroup GROUP("unit", {{"cp of a folder and its times", copiedFolder},
		{"mv to one destination", sharedDestination}});
}
