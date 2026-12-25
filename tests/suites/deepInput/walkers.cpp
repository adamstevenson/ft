// Folders in folders, paths of many parts and globs of many lists, for the commands that walk, copy, pack and match,
// all with a small stack.
#include "files.h"
#include "mcpClient.h"
#include "smallStack.h"
#include "testArchives.h"
#include "testCase.h"

#include <unistd.h>

namespace {
	// A path to more folders than this is longer than the system takes.
	constexpr long long DEEPEST = 1900;
	// What takes several looks at every path is tried with fewer folders and as much less stack, as the time grows with
	// the square of their number.
	constexpr long long DEEP = 600;
	constexpr long long KILOBYTES_FOR_DEEP = 128;
	// The longest argument a command line takes holds little more.
	constexpr long long MANY_PARTS = 60000;
	constexpr long long MANY_LEVELS = 200000;
	// Of a tar: the content is the name of the member after it.
	constexpr char LONG_NAME = 'L';

	programAnswer withLessStack(const Strings& arguments) {
		return programAnswer::of(smallStack::command("ft", arguments, KILOBYTES_FOR_DEEP), {.processorLimit = 30});
	}

	std::string deepPath(const std::string& top, long long folders = DEEP) {
		return top + "/" + text::repeat("d/", folders) + "f";
	}

	void listDeepTree(testCase& test) {
		test.write(deepPath("tree", DEEPEST), "needle\n");
		test.answers("ls walks it", smallStack::ft({"ls", "-r", "tree"}), 0, "1 file, 1900 dirs, 7 bytes");
		test.answers("find does", smallStack::ft({"find", "--name", "f", "tree"}), 0, "1 file, 7 bytes");
		test.answers("du does", smallStack::ft({"du", "tree"}), 0, "1,900 folders");
		test.answers("hash does", smallStack::ft({"hash", "tree"}), 0, "sha256 of 1 file");
	}

	void searchDeepTree(testCase& test) {
		test.write(deepPath("tree", DEEPEST), "needle\n");
		test.answers("grep walks it", smallStack::ft({"grep", "-r", "needle", "tree"}), 0, "1 matching line");
		test.answers("chmod does", smallStack::ft({"chmod", "--recursive", "u+x", "tree"}), 0, "changed 1 of 1,902 paths");
		test.answers("link does", smallStack::ft({"link", "--broken", "tree"}), 2, "no broken links");
	}

	void lookAround(testCase& test) {
		test.write(deepPath("tree"), "needle\n");
		test.write("near/a.txt", "needle\n");
		test.answers("grep looks for matches around the folder searched",
			withLessStack({"grep", "-r", "needle", "near"}), 0, "outside near");
		test.answers("ls takes ** through a deep tree", withLessStack({"ls", "tree/**"}), 0, "1 file");
		test.answers("and stops at the depth asked for", withLessStack({"ls", "--depth", "599", "tree"}), 0, "599 dirs");
	}

	void copyDeepTree(testCase& test) {
		test.write(deepPath("tree"), "content\n");
		test.makeFolder("into");
		test.answers("cp copies it", withLessStack({"cp", "tree", "into"}), 0, "1 file, 601 folders");
		test.write("other", "x");
		test.answers("cp merges it", withLessStack({"cp", "--force", "tree", "other", "into"}), 0, "2 files");
		test.same("with its content", test.read(deepPath("into/tree")), "content\n");
		test.answers("mv renames it", withLessStack({"mv", "into/tree", "moved"}), 0, "moved into/tree/ to moved/");
		test.answers("rm deletes what a rule selects in it",
			withLessStack({"rm", "--name", "f", "--recursive", "moved"}), 0, "deleted");
		test.check("the file is gone", !files::exists(deepPath("moved")));
	}

	// Another filesystem than that of the test's folder, where there is one.
	void moveDeepTree(testCase& test) {
		const auto shared = files::status("/dev/shm");
		if(!files::isWritable("/dev/shm") || !shared || shared->st_dev == files::status(test.folder())->st_dev) return;
		test.write(deepPath("tree"), "content\n");
		const std::string there = "/dev/shm/ft-deep-" + std::to_string(::getpid());
		test.answers("mv takes a deep tree to another filesystem", withLessStack({"mv", "tree", there}), 0,
			"went to another filesystem");
		test.check("the original is gone", !files::exists(test.pathOf("tree")));
		test.answers("and back", withLessStack({"mv", there, "tree"}), 0, "went to another filesystem");
		test.same("with its content", test.read(deepPath("tree")), "content\n");
		test.check("nothing is left there", !files::exists(there));
		programAnswer::of({"rm", "-rf", there});
	}

	void packDeepTree(testCase& test) {
		test.write(deepPath("tree"), "content\n");
		test.answers("a zip is made of a deep tree", withLessStack({"archive", "create", "tree.zip", "tree"}), 0,
			"1 file, 601 folders");
		test.answers("a tar is", test.ft({"archive", "create", "tree.tar.gz", "tree"}), 0, "1 file, 601 folders");
		for(const std::string name : {"tree.zip", "tree.tar.gz"}) {
			test.answers(name + " is listed", withLessStack({"archive", "list", name}), 0, "1 file, 601 folders");
		}
		test.answers("they are compared", withLessStack({"archive", "compare", "tree.zip", "tree.tar.gz"}), 2,
			"hold the same");
		const programAnswer ownTar = withLessStack({"archive", "create", "small.tar", "tree"});
		test.check("a tar program that runs out of stack is reported",
			ownTar.exit == 0 || ownTar.complains("tar could not pack: "), ownTar.all());
	}

	std::string tarWith(const std::string& name) {
		return testArchives::tarBlocks({"././@LongLink", name + '\0', LONG_NAME})
			+ testArchives::tarBlocks({name.substr(0, 100), "content\n"}) + testArchives::tarEnd();
	}

	void deepMembers(testCase& test) {
		test.write("deep.tar", tarWith(deepPath("tree", DEEPEST)));
		test.answers("a file below 1,900 folders is extracted",
			smallStack::ft({"archive", "--to", "out", "extract", "deep.tar"}), 0, "1 file");
		test.same("with its content", test.read("out/" + deepPath("tree", DEEPEST)), "content\n");

		test.write("long.tar", tarWith(text::repeat("d/", 3000) + "f"));
		test.answers("a path longer than the system takes is refused before anything is made",
			smallStack::ft({"archive", "--to", "never", "extract", "long.tar"}), 1, "and the system takes at most ");
		test.check("so nothing is", !files::exists(test.pathOf("never")));
		test.answers("it is listed", smallStack::ft({"archive", "list", "long.tar"}), 0, "1 file");

		test.write("many.tar", tarWith(text::repeat("d/", MANY_LEVELS) + "f"));
		const std::vector<Strings> calls = {{"list", "many.tar"}, {"compare", "many.tar", "long.tar"},
			{"--to", "never", "extract", "many.tar"}, {"--member", "f", "read", "many.tar"}};
		for(const Strings& call : calls) {
			Strings arguments = {"archive"};
			arguments.insert(arguments.end(), call.begin(), call.end());
			test.answers("a name of 200,000 folders is refused by " + text::join(" ", call), smallStack::ft(arguments), 1,
				"the archive holds a name of 400,001 bytes, and ft reads names of at most 16,384 bytes");
		}
	}

	void nestedArchives(testCase& test) {
		// Each is copied out and synced to the disk, which can take long on a busy one.
		constexpr long long ARCHIVES = 60;
		std::string content = "needle\n";
		std::string name = "a.txt";
		for(long long level = 0; level < ARCHIVES; level++) {
			content = testArchives::tarBlocks({name, content}) + testArchives::tarEnd();
			name = "in.tar";
		}
		test.write("nested.tar", content);
		const std::string member = text::repeat("in.tar/", ARCHIVES - 1) + "a.txt";
		test.answers("a file in 60 archives within one another is read",
			smallStack::ft({"archive", "--member", member, "read", "nested.tar"}), 0, "1:needle");

		std::string packed = "needle\n";
		for(int layer = 0; layer < 1000; layer++) packed = testArchives::gzip(packed);
		test.write("nested.gz", packed);
		test.answers("of 1,000 layers of gzip the first is opened", smallStack::ft({"archive", "list", "nested.gz"}), 0,
			"1 file");
	}

	void deepSnapshot(testCase& test) {
		// Saving took less stack for a folder than the other walks.
		constexpr long long FOLDERS = 1000;
		test.write(deepPath("tree", FOLDERS), "content\n");
		const programAnswer saved = withLessStack({"snapshot", "save", "tree"});
		test.answers("a deep tree is saved", saved, 0, "1 file, 8 bytes");
		const std::string label = "saved snapshot ";
		const std::string id = saved.output.substr(label.size(), std::string("20260101-000000-0000").size());
		test.answers("and compared", withLessStack({"snapshot", "--id", id, "diff"}), 2, "none of the 1 file changed");
		test.ft({"mv", "tree", "away"});
		test.answers("and restored with its folders", withLessStack({"snapshot", "--id", id, "restore"}), 0,
			"restored 1 of 1 file");
		test.same("with its content", test.read(deepPath("tree", FOLDERS)), "content\n");
		test.answers("and dropped", withLessStack({"snapshot", "--id", id, "drop"}), 0, id);
	}

	void longPaths(testCase& test) {
		test.write("one", "x");
		const std::string path = text::repeat("x/", MANY_PARTS) + "y";
		const std::string refusal = "has 120,001 bytes, and the system takes at most ";
		test.answers("mkdir refuses a path of 60,000 folders", smallStack::ft({"mkdir", path}), 1, refusal);
		test.answers("cp does", smallStack::ft({"cp", "--parents", "one", path}), 1, refusal);
		test.answers("mv does", smallStack::ft({"mv", "--parents", "one", path}), 1, refusal);
		test.answers("mv of pairs does", smallStack::ft({"mv", "--parents", "--pairs", "one", path}), 1, refusal);
		test.answers("link does", smallStack::ft({"link", "--target", "one", path}), 1, refusal);
		test.answers("archive does", smallStack::ft({"archive", "create", path + ".zip", "one"}), 1,
			"and the system takes at most ");
		test.answers("write does", smallStack::ft({"write", path}, {.input = "x"}), 1, refusal);
		test.answers("http does before it asks for anything",
			smallStack::ft({"http", "--save", path, "http://127.0.0.1:9/"}), 1, refusal);
		test.check("none makes the first folders", !files::exists(test.pathOf("x")));
		test.answers("ls says it is not there", smallStack::ft({"ls", path}), 1, "no such file or directory");
	}

	void longGlobs(testCase& test) {
		test.write("a/b/c.txt", "needle\n");
		const std::string refusal = "a pattern may have ";
		for(const std::string part : {"x*/", "**/", "**/./"}) {
			const std::string glob = text::repeat(part, MANY_PARTS / 3) + "*";
			test.answers("ls refuses a glob of many " + part, smallStack::ft({"ls", glob}), 1, refusal);
			test.answers("exclude refuses one of many " + part, smallStack::ft({"ls", "-r", "--exclude", glob, "a"}), 1,
				"a glob may have 100 folder and file names with a wildcard, and this one has 200");
		}
		const std::string most = text::repeat("**/", 100);
		test.answers("a glob with 100 of ** is matched", smallStack::ft({"ls", "a/b/" + most + "*.txt"}), 0, "1 file");
		test.answers("and one more is refused", smallStack::ft({"ls", "**/" + most + "*.txt"}), 1,
			"a pattern may have 100 folders named **, and this one has 101");
		test.answers("100 of them and 199 of * have stack enough",
			smallStack::ft({"ls", "a/b/" + most + text::repeat("*/", 199) + "*"}), 1, "no file matches");
		test.answers("exclude matches a glob with 100 wildcards",
			smallStack::ft({"ls", "-r", "--exclude", text::repeat("*/", 99) + "*", "a"}), 0, "c.txt");
	}

	void braceLists(testCase& test) {
		test.write("a.txt", "x");
		const std::string refusal = "the brace lists of a glob name over 100,000 globs";
		test.answers("many brace lists are refused", smallStack::ft({"ls", text::repeat("{a,b}", MANY_PARTS / 3)}), 1,
			refusal);
		test.answers("lists in one another are", smallStack::ft({"ls", text::repeat("{a,", MANY_PARTS / 3)
			+ text::repeat("}", MANY_PARTS / 3)}), 1, refusal);
		test.answers("in include too", smallStack::ft({"ls", "--include", text::repeat("{a,b}", MANY_PARTS / 3), "."}), 1,
			refusal);
		std::string choices = "{a,b";
		for(int number = 0; number < 2000; number++) choices += ",*/" + std::to_string(number);
		test.answers("a list of 2,000 choices is matched", smallStack::ft({"ls", choices + "}.txt"}), 0, "1 file");
		test.answers("so are ten lists", smallStack::ft({"ls", text::repeat("{a,}", 10) + ".txt"}), 0, "1 file");
	}

	void serverCalls(testCase& test) {
		test.write("a/b/c.txt", "needle\n");
		mcpClient server(smallStack::command("ft-mcp"), {});
		const std::string glob = test.folder() + "/" + text::repeat("x*/", MANY_LEVELS) + "*";
		const std::vector<std::pair<std::string, Json>> calls = {{"ft_ls", Json::object({{"paths", Json::list({glob})}})},
			{"ft_show", Json::object({{"files", Json::list({glob})}})},
			{"ft_grep", Json::object({{"pattern", "x"}, {"files", Json::list({glob})}})},
			{"ft_each", Json::object({{"files", Json::list({glob})}, {"step", Json::object({{"tool", "show"}})}})}};
		for(const auto& [tool, arguments] : calls) {
			const mcpClient::reply refused = server.call(tool, arguments);
			test.check(tool + " refuses a glob of 200,000 folders", refused.isError, refused.text.substr(0, 500));
		}
		const mcpClient::reply next = server.call("ft_ls", Json::object({{"paths", Json::list({test.folder() + "/a/**"})}}));
		test.check("and the server goes on", next.says("1 file"), next.text);
	}

	void deepJson(testCase& test) {
		const std::string open = "{\"a\":[\n";
		// Each is two levels, and JSON of over 512 is shown without a word on its arrays.
		constexpr long long MOST_ARRAYS = 255;
		test.write("deep.json", text::repeat(open, MOST_ARRAYS) + "{\"last\": 1}" + text::repeat("\n]}", MOST_ARRAYS)
			+ "\n");
		test.answers("show names the arrays of JSON in many levels", withLessStack({"show", "deep.json"}), 0,
			"arrays of records here: a (255 objects)");
		test.write("deeper.json", text::repeat(open, MANY_LEVELS) + "1" + text::repeat("\n]}", MANY_LEVELS) + "\n");
		test.answers("and reads JSON of 200,000 levels", smallStack::ft({"show", "deeper.json", "1", "3"}), 0, "{\"a\":[");
	}

	const testGroup GROUP("deepInput", {{"a deep tree listed", listDeepTree}, {"a deep tree searched", searchDeepTree},
		{"a deep tree beside the folder searched", lookAround}, {"a deep tree copied", copyDeepTree},
		{"a deep tree moved to another filesystem", moveDeepTree}, {"a deep tree packed", packDeepTree},
		{"members below many folders", deepMembers}, {"archives within archives", nestedArchives},
		{"a deep tree in a snapshot", deepSnapshot},
		{"paths of many folders", longPaths}, {"globs of many folders", longGlobs}, {"many brace lists", braceLists},
		{"calls of the server", serverCalls}, {"JSON of many levels", deepJson}});
}
