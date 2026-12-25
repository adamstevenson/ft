// ft git_status names the submodules it does not look into, and tells a file dated in the future from one just written.
#include "gitRepository.h"
#include "testCase.h"
#include "wallClock.h"
#include "wording.h"

namespace {
	const std::string NOTE = "changes inside submodules are not checked: ";

	void submodules(testCase& test) {
		const gitRepository inner("repo/sub");
		test.write("repo/sub/file", "one\n");
		inner.git({"add", "file"});
		inner.commit("inner");
		const gitRepository outer("repo");
		outer.git({"add", "sub"});
		outer.commit("outer");
		test.write("repo/sub/file", "changed\n");
		const programAnswer changed = test.ft({"git_status", "repo"});
		test.answers("a repository with a change in a submodule names it as not checked", changed, 0,
			NOTE + "sub; run git_status there");
		const programAnswer within = test.ft({"git_status", "repo/sub"});
		test.check("one without submodules has no such note", within.says("1 unstaged") && !within.says(NOTE),
			within.all());
	}

	void futureDates(testCase& test) {
		const gitRepository repository("repo");
		test.write("repo/late.txt", "text\n");
		constexpr long long THREE_DAYS = 3 * 24 * 3600 + 1800;
		test.setTime("repo/late.txt", wallClock::now() + THREE_DAYS);
		test.answers("a file dated in the future is said to be", test.ft({"git_status", "repo"}), 0,
			"(written in the future, by 3d00h)");
	}

	void agoInWords(testCase& test) {
		const long long now = wallClock::now();
		test.same("a moment that has passed", duration::ago(now - 7200), "2h00m ago");
		test.same("a clock that is a second ahead is no future", duration::ago(now + 1), "0s ago");
	}

	const testGroup GROUP("unit", {{"submodules that are not checked", submodules},
		{"a file dated in the future", futureDates}, {"how long ago in words", agoInWords}});
}
