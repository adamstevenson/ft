// Two calls of ft tools at once: neither loses the other's change.
#include "files.h"
#include "settingsSuite.h"

namespace {
	void twoAtOnce(testCase& test) {
		constexpr int ROUNDS = 40;
		const Json both = Json::list({"ft_dns", "ft_http"});
		int lost = 0;
		std::string last;
		for(int round = 0; round < ROUNDS; round++) {
			settingsSuite::use(test, Json::object());
			startedProgram first({builtPrograms::path("ft"), "tools", "off", "http"});
			startedProgram second({builtPrograms::path("ft"), "tools", "off", "dns"});
			const bool isDone = first.ending().exit == 0 && second.ending().exit == 0;
			last = test.read(settingsSuite::file());
			const Json off = Json::parse(last).value["tools"]["off"];
			if(!isDone || off.items().size() != both.items().size()) lost++;
		}
		test.check("both tools are off after every round", lost == 0,
			std::to_string(lost) + " rounds lost one; " + last);
		test.same("nothing is left beside the file",
			files::names(files::folderOf(settingsSuite::file())).value_or(Strings()),
			Strings{"config.json"});
	}

	const testGroup GROUP("settings", {{"two changes at once", twoAtOnce}});
}
