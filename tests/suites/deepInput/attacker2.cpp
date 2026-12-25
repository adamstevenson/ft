// Archives whose names lead through thousands of folders. Work done once for every folder of every name took minutes.
#include "mcpClient.h"
#include "smallStack.h"
#include "testArchives.h"
#include "testCase.h"

namespace {
	constexpr long long SECONDS = 15;
	constexpr long long FOLDERS = 8000;
	constexpr int MEMBERS = 400;
	// Of a tar: the content is the name of the member after it.
	constexpr char LONG_NAME = 'L';

	programAnswer archive(const Strings& arguments) {
		Strings words = {"archive"};
		words.insert(words.end(), arguments.begin(), arguments.end());
		return smallStack::ft(words, {.processorLimit = SECONDS});
	}

	std::string longMember(const std::string& name) {
		return testArchives::tarBlocks({"././@LongLink", name + '\0', LONG_NAME})
			+ testArchives::tarBlocks({name.substr(0, 100), "content\n"});
	}

	// As many files as asked for, each in the same folder far down.
	std::string tarOfDeepFiles(const std::string& firstName) {
		const std::string folder = text::repeat("d/", FOLDERS);
		std::string tar = longMember(folder + firstName);
		for(int number = 1; number < MEMBERS; number++) tar += longMember(folder + std::to_string(number));
		return tar + testArchives::tarEnd();
	}

	void manyDeepNames(testCase& test) {
		test.write("one.tar", tarOfDeepFiles("a"));
		test.write("two.tar", tarOfDeepFiles("b"));
		test.answers("they are listed", archive({"list", "one.tar"}), 0, "one.tar holds 400 files");
		test.answers("compared", archive({"compare", "one.tar", "two.tar"}), 0, "1 file only in one.tar");
		test.answers("and one is found by its last name", archive({"--member", "a", "read", "one.tar"}), 0, "1:content");
		test.answers("a long name that is not there is looked for",
			archive({"--member", text::repeat("x/", 50000) + "a", "read", "one.tar"}), 1, "holds no file named x/x/");
	}

	void longArchivePath(testCase& test) {
		constexpr long long PATH_FOLDERS = 1000000;
		test.write("a.tar", testArchives::tarBlocks({"in/a.txt", "needle\n"}) + testArchives::tarEnd());
		mcpClient server(smallStack::command("ft-mcp"), {});
		const Json missing = Json::object({{"action", "list"},
			{"archive", test.folder() + "/" + text::repeat("a/", PATH_FOLDERS) + "b.tar"}});
		const auto [refusal, seconds] = server.measured("ft_archive", missing);
		test.check("an archive below a million folders is not there", refusal.isError && refusal.says("no such archive"),
			refusal.text.substr(0, 500));
		test.check("which is said at once", seconds < SECONDS, std::to_string(seconds) + " s");
		const std::string member = "a.tar/" + text::repeat("x/", 5000) + "a.txt";
		test.answers("a member behind an archive's path may be longer than a path", archive({"read", member}), 1,
			"a.tar holds no file named x/x/");
		test.answers("and a short one is read", archive({"read", "a.tar/in/a.txt"}), 0, "1:needle");
	}

	// What counts as held or as a folder above a name, for names that sort between a folder and what is in it.
	void namesBesideFolders(testCase& test) {
		const auto link = [](const std::string& name, const std::string& target) {
			return testArchives::tarBlocks({.name = name, .kind = '2', .linkTarget = target});
		};
		test.write("links.tar", testArchives::tarBlocks({"a/b/f", "x"}) + testArchives::tarBlocks({"a-b", "x"})
			+ testArchives::tarBlocks({"a/b.txt", "x"}) + link("to-folder", "a/b") + link("to-none", "a/bb")
			+ link("out", "a") + testArchives::tarBlocks({"out/f", "x"}) + testArchives::tarBlocks({"a-b/f", "x"})
			+ link("way", "x/../out/b") + testArchives::tarEnd());
		const programAnswer listed = archive({"list", "links.tar"});
		test.answers("a link to a folder no entry names is held", listed, 0, "to-folder -> a/b\n");
		test.answers("one to a name nothing has is not", listed, 0, "to-none -> a/bb (not in the archive)\n");
		test.answers("a file inside a link is refused", listed, 0, "out/f (inside out, a link the archive makes)");
		test.answers("so is one inside a file", listed, 0, "a-b/f (inside a-b, a file the archive makes)");
		test.answers("and a link that leads through another", listed, 0, "way (a link to x/../out/b, through out");
		test.answers("extract makes nothing of it", archive({"--to", "into", "extract", "links.tar"}), 1,
			"refused 3 unsafe entries");
	}

	void longBase(testCase& test) {
		mcpClient server(smallStack::command("ft-mcp"), {});
		const mcpClient::reply refusal = server.call("ft_mkdir", Json::object({{"paths", Json::list({"in"})},
			{"base", "/" + text::repeat("a/", FOLDERS) + "b"}}));
		test.check("a short name in a base that is too long is refused with the base",
			refusal.isError && refusal.says("the path /a/a/a/") && refusal.says("has 16,005 bytes"), refusal.text);
	}

	const testGroup GROUP("deepInput", {{"a base that is too long", longBase},
		{"many deep names in an archive", manyDeepNames},
		{"an archive with a long path", longArchivePath}, {"names beside folders in an archive", namesBesideFolders}});
}
