// What a ** in exclude stands for: any number of folders, as in the paths of the same call.
#include "testCase.h"

namespace {
	void writeTree(testCase& test) {
		for(const std::string name : {"a.txt", "sub/b.txt", "sub/deep/c.txt", "sub/deep/er/d.txt"}) {
			test.write("tree/" + name, "needle\n");
		}
	}

	// The files find lists below tree, without their sizes and times.
	std::string found(testCase& test, const std::string& exclude) {
		const programAnswer answer = test.ft({"find", "--type", "f", "--exclude", exclude, "."},
			{.folder = test.pathOf("tree")});
		Strings names;
		for(const std::string& line : answer.lines()) {
			const std::size_t name = line.find("  ./");
			if(name != text::npos) names.push_back(line.substr(name + 4));
		}
		return text::join(" ", names);
	}

	void atAnyDepth(testCase& test) {
		writeTree(test);
		const std::vector<std::pair<std::string, std::string>> excluded = {
			{"**/*.txt", ""},
			{"**/a.txt", "sub/b.txt sub/deep/c.txt sub/deep/er/d.txt"},
			{"**/er", "a.txt sub/b.txt sub/deep/c.txt"},
			{"**/er/**", "a.txt sub/b.txt sub/deep/c.txt"},
			{"sub/**", "a.txt"},
			{"sub/**/d.txt", "a.txt sub/b.txt sub/deep/c.txt"},
			{"sub/**/b.txt", "a.txt sub/deep/c.txt sub/deep/er/d.txt"},
			{"**/deep/**/*.txt", "a.txt sub/b.txt"},
			{"sub/*/*.txt", "a.txt sub/b.txt sub/deep/er/d.txt"},
		};
		for(const auto& [glob, left] : excluded) test.same("find leaves out " + glob, found(test, glob), left);
	}

	void inOtherTools(testCase& test) {
		writeTree(test);
		test.answers("grep leaves out a file at any depth",
			test.ft({"grep", "-r", "-c", "--exclude", "sub/**/d.txt", "needle", "tree/sub", "tree/a.txt"}), 0,
			"4 of 4 files match");
		test.answers("below the folder searched", test.ft({"grep", "-r", "-c", "--exclude", "**/deep/**/d.txt", "needle",
			"tree"}), 0, "3 of 3 files match");
		test.answers("a folder is not inside itself", test.ft({"ls", "--exclude", "**/sub/**", "tree"}), 0, "sub/");
	}

	void manyFolders(testCase& test) {
		const std::string deep = text::repeat("a/", 60) + "end.txt";
		test.write("deep/" + deep, "needle\n");
		const std::string glob = text::repeat("**/a/", 40) + "none.txt";
		test.inTime("many ** take no longer than the path is", test.ft({"find", "--exclude", glob, "deep"}), 5);
	}

	const testGroup GROUP("search", {{"** in exclude", atAnyDepth}, {"** in the exclude of grep and ls", inOtherTools},
		{"many ** in exclude", manyFolders}});
}
