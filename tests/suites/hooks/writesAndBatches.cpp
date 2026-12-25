// ft-hook's ftNudge asks for one ft_batch only when ft_batch could have done all of it, and it makes no new file.
#include "hookChecks.h"

namespace {
	const Strings NUDGE = {"ftNudge"};

	Json writing(const std::string& path, const std::string& session) {
		return hookChecks::ftCall("ft_write", Json::object({{"file", path}, {"content", "x"}}), session,
			path + ": created 1 line(s)");
	}

	Json editing(const std::string& path, const std::string& session) {
		return hookChecks::ftCall("ft_batch", Json::object({{path, hookChecks::replacing("x", "y")}}), session);
	}

	void newFilesAmongEdits(testCase& test) {
		const hookChecks checks(test, {builtPrograms::path("ft-hook")});
		checks.isQuiet("a first new file is no news", NUDGE, writing("/t/n1.php", "files"));
		checks.isQuiet("nor is a second one", NUDGE, writing("/t/n2.php", "files"));
		checks.isQuiet("nor an edit after them", NUDGE, editing("/t/a.php", "files"));
		checks.isQuiet("nor a new file after that", NUDGE, writing("/t/n3.php", "files"));
		checks.says("a second ft_batch is, and the advice was not used up", NUDGE, editing("/t/b.php", "files"),
			"ONE ft_batch");
	}

	const testGroup GROUP("hooks", {{"new files among edits", newFilesAmongEdits}});
}
