// Globs whose wildcard could stand for . or .., the folder above among them: as in bash they match neither.
#include "files.h"
#include "testCase.h"

#include <sys/stat.h>

namespace {
	const std::string OWN = "above/project/";

	long long modeOf(const testCase& test, const std::string& name) {
		struct stat status = {};
		if(::stat(test.pathOf(name).c_str(), &status) != 0) return 0;
		return status.st_mode & 07777;
	}

	void modesOfHiddenFiles(testCase& test) {
		const Strings hidden = {OWN + ".env", OWN + ".cfg/own.txt"};
		const Strings others = {"above/other/precious.txt", "above/top.txt", OWN + "plain.txt"};
		for(const Strings& names : {hidden, others}) {
			for(const std::string& name : names) test.write(name, "text\r\n", 0644);
		}
		const programAnswer answer =
			test.ft({"chmod", "--recursive", "go-r", ".*"}, {.folder = test.pathOf(OWN)});
		test.check("chmod --recursive '.*' ends well", answer.exit == 0, answer.all());
		for(const std::string& name : hidden) test.same(name + " is changed", modeOf(test, name), 0600);
		for(const std::string& name : others) test.same(name + " is left alone", modeOf(test, name), 0644);
	}

	void linesOfFilesAbove(testCase& test) {
		test.write("above/top.txt", "above\r\n");
		test.write(OWN + ".cfg/own.txt", "own\r\n");
		const programOptions inProject = {.folder = test.pathOf(OWN)};
		test.ft({"encoding", "--to-lf", ".*/*.txt"}, inProject);
		test.same("a file in a hidden folder is rewritten", test.read(OWN + ".cfg/own.txt"), "own\n");
		test.same("one in the folder above is not", test.read("above/top.txt"), "above\r\n");
		test.ft({"encoding", "--to-lf", "../*.txt"}, inProject);
		test.same("a glob that spells out the folder above reaches it", test.read("above/top.txt"), "above\n");
	}

	void matches(testCase& test) {
		test.write(".a/b", "");
		test.write("c/.d", "");
		test.same("one wildcard", files::matching(".*"), Strings{".a"});
		test.same("a wildcard in brackets", files::matching("c/.[.d]*"), Strings{"c/.d"});
		test.same("one below a folder that is spelled ..", files::matching("c/../.*"), Strings{"c/../.a"});
		test.same("an empty segment does not shift the others", files::matching("./c//.*"), Strings{"./c//.d"});
	}

	const testGroup GROUP("unit", {{"modes behind a glob of hidden files", modesOfHiddenFiles},
		{"line ends behind a glob of hidden folders", linesOfFilesAbove}, {"globs of hidden names", matches}});
}
