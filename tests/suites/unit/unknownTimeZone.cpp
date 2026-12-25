// A TZ that names no time zone: dates are in UTC, a note says so, and no search without a result fails for it.
#include "mcpClient.h"
#include "testCase.h"
#include "testEnvironment.h"

namespace {
	const std::string NOTE = "TZ names no time zone: 'EDT', so dates are in UTC";
	const Strings NOTHING_FOUND = {"find", "--newer", "2030-01-01", "folder"};

	startOptions withUnknownZone() {
		return {.environment = testEnvironment::with({{"TZ", "EDT"}, {"FT_ZONE", std::nullopt}})};
	}

	void commands(testCase& test) {
		test.write("folder/file.txt", "text\n");
		const programOptions options = {.environment = withUnknownZone().environment};
		const programAnswer none = test.ft(NOTHING_FOUND, options);
		test.answers("a search that finds nothing says so", none, 2, "folder");
		test.check("with a note on the zone", none.says(NOTE) || none.complains(NOTE), none.all());
		const programAnswer listed = test.ft({"find", "--newer", "2020-01-01", "folder"}, options);
		test.answers("one that finds a file lists it", listed, 0, "file.txt");
		test.check("with the note too", listed.says(NOTE) || listed.complains(NOTE), listed.all());
	}

	void serverCalls(testCase& test) {
		test.write("folder/file.txt", "text\n");
		constexpr double SOON_SECONDS = 20;
		mcpClient server(withUnknownZone());
		const Json search = Json::object({{"base", test.folder()}, {"paths", Strings{"folder"}}, {"newer", "2030-01-01"}});
		const std::vector<std::pair<std::string, Json>> calls = {{"ft_find", search},
			{"ft_find", search.with(Json::object({{"newer", "2020-01-01"}}))}};
		for(const auto& [tool, arguments] : calls) {
			const Json reply = server.request("tools/call",
				Json::object({{"name", tool}, {"arguments", arguments}}));
			const std::string text = reply["result"]["content"].at(0)["text"].text();
			test.check("the server answers with the note on the zone", text::contains(text, NOTE), reply.plain());
		}
		server.server().closeInput();
		test.same("and ends with its input", server.server().ending(SOON_SECONDS).exit, 0);
	}

	const testGroup GROUP("unit", {{"commands with an unknown time zone", commands},
		{"a server with an unknown time zone", serverCalls}});
}
