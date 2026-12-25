// Which files a glob, a walk and exclude take, and what is said of those that cannot be read.
#include "files.h"
#include "hash.h"
#include "regex.h"
#include "searchChecks.h"
#include "testArchives.h"

using searchChecks::joined;

namespace {
	void foldersNamedLikeGlobs(testCase& test) {
		for(const std::string& folder : Strings{"app/[id]", "app/(shop)/[slug]", "app/plain", "app/a*b", "app/back\\slash"}) {
			test.write(folder + "/page.tsx", "foo\n");
			test.write(folder + "/deep/more/page.tsx", "foo\n");
		}
		test.answers("** goes into folders named like globs", test.ft({"grep", "foo", "app/**/*.tsx"}), 0,
			"in 10 of 10 files");
		test.answers("and so do two of them", test.ft({"grep", "foo", "app/**/more/**/*.tsx"}), 0, "in 5 of 5 files");
	}

	void mostFolders(testCase& test) {
		constexpr int FOLDERS_READ = 20000;
		test.write("many/found.txt", "foo\n");
		for(int number = 0; number <= FOLDERS_READ; number++) files::makeFolder("many/" + std::to_string(number));
		test.answers("** says where it stops", test.ft({"grep", "foo", "many/**/*.txt"}), 0,
			"many/** covers only the first 20,000 folders");
		files::removeFolder("many/" + std::to_string(FOLDERS_READ - 1));
		files::removeFolder("many/" + std::to_string(FOLDERS_READ));
		test.same("and nothing when it reaches them all", test.ft({"grep", "foo", "many/**/*.txt"}).lines(),
			Strings{"1 matching line in many/found.txt", "1:foo"});
	}

	void byteOrder(testCase& test) {
		for(const std::string& folder : Strings{"1", "2", "3", "10", "20", "100"}) {
			test.write("order/" + folder + "/a.txt", "foo\n");
		}
		Strings folders;
		for(const std::string& row : test.ft({"grep", "-r", "^foo", "order"}).lines()) {
			folders.push_back(regex::replace("~^order/(\\d+)/.*~", "$1", row));
		}
		folders.erase(folders.begin());
		test.same("a tree is searched in byte order", folders, Strings{"1", "10", "100", "2", "20", "3"});
	}

	void globsInTime(testCase& test) {
		for(int number = 0; number < 10000; number++) {
			test.write("glob/f" + std::to_string(number) + ".txt", "foo " + std::to_string(number) + "\n");
		}
		searchChecks::answersWithin(test, "a glob of one folder", 2.5, {"grep", "-c", "foo 77", "glob/*.txt"},
			"111 matching lines");
	}

	void otherCase(testCase& test) {
		test.write("cased/deep/more/Notes.TXT", "x\n");
		test.answers("** passes over a name in another case", test.ft({"grep", "x", "cased/**/*.txt"}), 1, "Notes.TXT");
	}

	void writeFilesToLeave(testCase& test) {
		for(const std::string& name : Strings{"a.php", "vendor/b.php", "lib/vendor/c.php"}) {
			test.write("leaving/src/" + name, "taken\n");
		}
	}

	void excludedFromSearch(testCase& test) {
		writeFilesToLeave(test);
		struct leaving {
			std::string exclude;
			std::string glob;
			std::string only;
		};
		for(const auto& [exclude, glob, only] : std::vector<leaving>{
			{"vendor", "leaving/src/**/*.php", "leaving/src/a.php"},
			{"vendor", "leaving/src/vendor/*.php", "leaving/src/vendor/b.php"},
			{"vendor", "leaving/*/lib/**/*.php", ""},
			{"lib/vendor", "leaving/src/**/c.php", ""}}) {
			const programAnswer answer = test.ft({"grep", "--exclude", exclude, "taken", glob});
			if(only.empty()) {
				test.answers("exclude " + exclude + " leaves nothing of " + glob, answer, 2, "no file to search");
			} else {
				test.answers("exclude " + exclude + " leaves one file of " + glob, answer, 0, "1 matching line in " + only);
			}
		}
		test.answers("nor does a walk of the folders a glob names enter one",
			test.ft({"grep", "-r", "--exclude", "vendor", "taken", "leaving/src/*"}), 0, "1 matching line in leaving/src/a.php");

		test.write("around/.git/HEAD", "");
		test.write("around/src/a.txt", "sought\n");
		test.write("around/old/b.txt", "sought\n");
		test.same("nor does the look around the search",
			test.ft({"grep", "-r", "--exclude", "old", "sought", "around/src"}).lines(),
			Strings{"1 matching line in around/src/a.txt", "1:sought"});
	}

	// Each .php file of the folder the text names, once.
	Strings filesNamedIn(const std::string& printed) {
		Strings named;
		for(const regex::match& path : regex::all("~leaving/[\\w/]+\\.php~", printed)) {
			if(!text::isOneOf(path[0], named)) named.push_back(path[0]);
		}
		return named;
	}

	void excludedFromListings(testCase& test) {
		writeFilesToLeave(test);
		const std::vector<std::pair<std::string, std::string>> kept = {{"leaving/src/**/*.php", "leaving/src/a.php"},
			{"leaving/src/*", "leaving/src/a.php"}, {"leaving/src/vendor/*.php", "leaving/src/vendor/b.php"}};
		for(const std::string& command : Strings{"find", "ls", "du", "hash"}) {
			for(const auto& [glob, file] : kept) {
				test.same(command + " --exclude vendor keeps to the same files of " + glob,
					filesNamedIn(test.ft({command, "--exclude", "vendor", glob}).all()), Strings{file});
			}
			test.answers(command + " names the glob that exclude leaves nothing of",
				test.ft({command, "--exclude", "vendor", "leaving/*/lib/**/*.php"}), 2, "leaving/*/lib/**/*.php");
		}
	}

	// What a walk or a glob meets and cannot read.
	void writeUnreadable(testCase& test) {
		Strings sums;
		for(int number = 1; number <= 3000; number++) sums.push_back(hash::ofText(std::to_string(number), "md5"));
		test.write("mixed/a.txt", "held\n");
		test.write("mixed/cut.txt.gz", text::part(testArchives::gzip(text::join("\n", sums)), 0, 9000));
		test.write("mixed/locked.txt", "held\n");
		files::setMode("mixed/locked.txt", 0);
		test.makeLink("nowhere", "mixed/gone.txt");
		test.makePipe("mixed/pipe.txt");
		test.write("mixed/closed/b.txt", "held\n");
		files::setMode("mixed/closed", 0);
	}

	void unreadableInGlob(testCase& test) {
		writeUnreadable(test);
		test.same("a glob goes on past what it cannot read", test.ft({"grep", "held", "mixed/*.txt"}).lines(),
			Strings{"1 matching line in mixed/a.txt", "1:held", "note: not searched: mixed/gone.txt (a broken symlink), "
				"mixed/locked.txt (Permission denied), mixed/pipe.txt (a named pipe)"});
		test.answers("** names the folder too", test.ft({"grep", "held", "mixed/**/a.txt"}), 0,
			"could not read mixed/closed/");
		test.answers("a file given by name still fails the search",
			test.ft({"grep", "held", "mixed/a.txt", "mixed/locked.txt"}), 1, "mixed/locked.txt");
	}

	void unreadableInWalk(testCase& test) {
		writeUnreadable(test);
		const std::string damaged = "mixed/cut.txt.gz (does not decompress: unexpected end of file)";
		for(const Strings& mode : std::vector<Strings>{Strings{}, Strings{"--multiline"}, Strings{"--block"}}) {
			const programAnswer found = test.ft(joined({Strings{"grep", "-r"}, mode, Strings{"held", "mixed"}}));
			test.answers("and so does a walk " + text::join(" ", mode), found, 0,
				"note: not searched: " + damaged + ", mixed/locked.txt (Permission denied)");
			test.answers("which names the folder it could not enter", found, 0, "note: could not read mixed/closed/");
			test.answers("and the link it passed over", found, 0, "skipped 1 symbolic link: mixed/gone.txt");
			const programAnswer missed = test.ft(joined({Strings{"grep", "-r"}, mode, Strings{"nowhere", "mixed"}}));
			test.answers("no match says the same", missed, 2, "; not searched: " + damaged + ", mixed/locked.txt");
			test.answers("of the folder too", missed, 2, "; could not read mixed/closed/");
		}
	}

	void severalPathsToOneFile(testCase& test) {
		test.write("reached/app.log", "E one\nE two\n");
		test.write("reached/app.log.1", "E three\n");
		test.makeLink("app.log", "reached/current");
		for(const Strings& paths : std::vector<Strings>{Strings{"reached/app.log", "reached/app.log*"},
			Strings{"reached/app.log*", "reached/app.log", "./reached/app.log"},
			Strings{"reached/app.log", "reached/current", "reached/app.log.1"},
			Strings{"reached", "./reached", "reached/app.log"}}) {
			test.same("counts once: " + text::join(" ", paths),
				test.ft(joined({Strings{"grep", "-r", "E "}, paths})).lines()[0],
				"3 matching lines in 2 of 2 files (reached/app.log 2, reached/app.log.1 1)");
		}
	}

	const testGroup GROUP("search", {{"folders named like globs", foldersNamedLikeGlobs},
		{"the most folders of **", mostFolders}, {"the order of a walk", byteOrder},
		{"a glob of 10,000 files", globsInTime}, {"a name in another case", otherCase},
		{"what exclude keeps from a search", excludedFromSearch}, {"what exclude keeps from a listing", excludedFromListings},
		{"a glob past what cannot be read", unreadableInGlob}, {"a walk past what cannot be read", unreadableInWalk},
		{"several paths to one file", severalPathsToOneFile}});
}
