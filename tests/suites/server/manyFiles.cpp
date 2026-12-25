// Calls that must not grow slow or large with what they are given, and what one call may remember of another.
#include "hash.h"
#include "regex.h"
#include "serverChecks.h"
#include "testEnvironment.h"

using serverChecks::atHome;

namespace {
	void filesOfOneCall(testCase& test) {
		Strings many;
		for(int number = 0; number < 400; number++) {
			const std::string digits = std::to_string(number);
			many.push_back("many/d" + digits + "/f" + digits + ".txt");
			test.write(many.back(), "one\n");
		}
		mcpClient server(atHome(test));
		const Strings hundred(many.begin(), many.begin() + 100);
		const double few = server.measured("ft_show", Json::object({{"files", hundred}})).second;
		const auto [answer, all] = server.measured("ft_show", Json::object({{"files", many}}));
		test.check("400 files are all shown", answer.says("400 reads"), answer.text);
		test.check("and cost four times what 100 do, not sixteen", all < 8 * few + 0.2, text::format("%.3f, %.3f", few, all));
	}

	// What such a file begins with looks like the number of a line.
	void longRangeOfBytes(testCase& test) {
		test.write("long.txt", "12:" + text::repeat("x", 100000));
		mcpClient server(atHome(test));
		const mcpClient::reply answer =
			server.call("ft_show", Json::object({{"file", "long.txt"}, {"bytes", "1-100000"}}));
		test.check("a range of bytes too long for one answer goes on by its bytes", answer.says("\n12:xxx")
			&& answer.says("only these bytes fit in this answer; bytes=\""), text::part(answer.text, 0, 300));
	}

	void rotationsLeftOut(testCase& test) {
		test.write("other.txt", "one\n");
		test.write("logs/app.log", "a\n");
		test.write("logs/app.log.1", "b\n");
		mcpClient server(atHome(test));
		const mcpClient::reply without =
			server.call("ft_show", Json::object({{"files", Json::list({"logs/app.log", "other.txt"})}}));
		test.check("a rotation left out of a read is named", without.says("app.log.1"), without.text);
		const mcpClient::reply with =
			server.call("ft_show", Json::object({{"files", Json::list({"logs/app.log", "logs/app.log.1"})}}));
		test.check("and not one the same call reads", !with.says("rotation"), with.text);
	}

	Json listingOf(const std::string& folder) {
		return Json::object({{"paths", Json::list({folder})}, {"limit", 1}});
	}

	double secondsOfFive(mcpClient& server, const std::string& folder) {
		const double usedBefore = server.processorSeconds();
		for(int again = 0; again < 5; again++) server.call("ft_ls", listingOf(folder));
		return server.processorSeconds() - usedBefore;
	}

	void pairsOfFolders(testCase& test) {
		mcpClient server(atHome(test));
		for(int folder = 0; folder < 12; folder++) {
			const std::string name = "pairs/p" + std::to_string(folder);
			for(int number = 0; number < 1000; number++) {
				test.write(name + "/only" + std::to_string(folder) + "-" + std::to_string(number), "");
			}
			server.call("ft_ls", listingOf(name));
		}
		mcpClient fresh(atHome(test));
		const double alone = secondsOfFive(fresh, "pairs/p0");
		const double beside = secondsOfFive(server, "pairs/p0");
		test.check("a folder listed again is not compared by reading all others", beside < 3 * alone + 0.2,
			text::format("%.3f, alone %.3f", beside, alone));

		test.write("old/a", "1");
		test.write("old/b", "2");
		test.write("new/a", "1");
		test.write("new/b", "3");
		server.call("ft_ls", Json::object({{"paths", Json::list({"old"})}}));
		const mcpClient::reply second = server.call("ft_ls", Json::object({{"paths", Json::list({"new"})}}));
		test.check("two versions of a folder are still named", second.says("hold 2 files under the same names"), second.text);
	}

	Json replaced(const std::string& anchor, const std::string& with) {
		return Json::object({{"op", "replace"}, {"anchor", anchor}, {"with", with}});
	}

	// Large edits left out of a second batch.
	void editsLeftOut(testCase& test) {
		std::string content;
		Json missing = Json::list();
		Json putRight = Json::list();
		for(int block = 0; block < 16; block++) {
			const std::string name = "block" + std::to_string(block);
			std::string lines;
			for(int line = 0; line < 100; line++) {
				const std::string place = name + " " + std::to_string(line) + " ";
				lines += place + hash::ofText(place, "md5") + " end\n";
			}
			content += lines;
			missing.push(replaced(regex::replace("~ 50 \\w+~", " 50 other", lines), "first " + std::to_string(block) + "\n"));
			if(block < 8) putRight.push(replaced(lines, "second " + std::to_string(block) + "\n"));
		}
		test.write("blocks.txt", content);
		const std::string path = test.pathOf("blocks.txt");
		mcpClient server(atHome(test));
		server.call("ft_batch", Json::object({{path, missing}}));
		const auto [answer, took] = server.measured("ft_batch", Json::object({{path, putRight}}));
		test.check("the edits a second batch left out are named, and not those it put right",
			answer.says("left out 8 edits") && answer.says("block8 0 ") && !answer.says("block7 0 "), answer.text);
		test.check("without a long comparison", took < 2, std::to_string(took));
	}

	void memoryGivenBack(testCase& test) {
		constexpr long long MOST_KILOBYTES = 30 * 1024;
		test.write("small.txt", "small\n");
		mcpClient server(atHome(test));
		const std::string statusFile = "/proc/" + std::to_string(server.pid()) + "/status";
		// The C library treats a block by the sizes of those freed before it, so one message alone tells little.
		for(const long long megabytes : {20, 5, 31}) {
			const std::string input = text::repeat("x", megabytes * 1000000);
			server.call("ft_exec", Json::object({{"command", "sort"}, {"stdin", input}}));
			server.call("ft_show", Json::object({{"file", "small.txt"}}));
			test.check("a message of " + std::to_string(megabytes) + " MB is given back", waitFor([&]() {
				const std::optional<regex::match> resident = regex::first("~VmRSS:\\s*(\\d+)~", test.read(statusFile));
				return resident && text::toInteger((*resident)[1]) < MOST_KILOBYTES;
			}), test.read(statusFile));
		}
	}

	const testGroup GROUP("server", {{"400 files in one call", filesOfOneCall},
		{"a long range of bytes", longRangeOfBytes},
		{"rotations left out of a read", rotationsLeftOut}, {"pairs of listed folders", pairsOfFolders},
		{"large edits left out", editsLeftOut}, {"the memory of large messages", memoryGivenBack}});
}
