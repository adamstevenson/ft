#include "hook.h"
#include "regex.h"
#include "shellCommand.h"

#include <algorithm>

namespace {
	// The most the finite bounds of a pattern may add up to.
	constexpr long long BOUND_SUM_LIMIT = 32;

	// A call of ugrep, whose arguments are its first group.
	const std::string UGREP = R"re(~(?:^|[\s|;&("'`\\])(?:[^\s|;&("'`]*/)?ug(?:rep)?(?=\s)((?:[ \t]+)re"
		+ shellCommand::WORD + ")*+)~";

	// The single letters that take no value, of which several may stand behind one dash.
	const std::string FLAGS = "[abcEGHhIijLlnopqRrSsTUuVvWwXxYyz0-9]*";

	// The single letters whose value may be the next word.
	const std::string VALUED = "[ABCDdefgJKMmNOt]";

	// -P compiles the same pattern in constant memory, and to -F it is plain text without any repeats.
	bool isSearchedCheaply(const std::string& arguments) {
		static const std::string CHEAP = "~^['\"]?-(?:" + FLAGS + "[PF]|-(?:perl-regexp|fixed-strings)['\"]?$)~";
		static const std::string TAKES_NEXT_WORD = "~^-(?:" + FLAGS + VALUED + "|-regexp|-file)$~";
		bool isValue = false;
		for(const regex::match& word : regex::all("~" + shellCommand::WORD + "~", arguments)) {
			if(!isValue && regex::matches(CHEAP, word[0])) return true;
			isValue = !isValue && regex::matches(TAKES_NEXT_WORD, word[0]);
		}
		return false;
	}

	long long boundSum(const std::string& arguments) {
		long long sum = 0;
		for(const regex::match& bound : regex::all(R"(~\\?\{(?:\d*,)?(\d+)\\?\}~)", arguments)) {
			sum += std::min(text::toInteger(bound[1]), BOUND_SUM_LIMIT);
		}
		return sum;
	}

	bool isCostly(const regex::match& call) {
		return !isSearchedCheaply(call[1]) && boundSum(call[1]) >= BOUND_SUM_LIMIT;
	}

	// ugrep unrolls {0,220} into a table of gigabytes before it reads any input. grep and rg keep theirs small.
	class searchGuard : public hook {
	public:
		std::string name() const override { return "searchGuard"; }
		std::string purpose() const override { return "refuses a ugrep pattern that would take gigabytes of memory"; }
		hookPlace place() const override { return {.event = "PreToolUse", .matcher = "Bash"}; }

		void answer(const hookCall& call) const override {
			const std::string command =
				shellCommand::withoutLineJoins(shellCommand::withoutComments(call.shellCommand()));
			if(std::ranges::none_of(regex::all(UGREP, command), isCostly)) return;
			hookCall::deny("search-guard: ugrep's default engine unrolls bounded repeats like {0,220} into a DFA whose state "
				"table can reach gigabytes before reading any input. Re-run the same pattern with ugrep -P (PCRE2 engine, flat "
				"memory), or use rg, or keep the total of all finite {n,m} bounds under " + std::to_string(BOUND_SUM_LIMIT) + ".");
		}
	};
}

std::unique_ptr<hook> hookKinds::searchGuard() {
	return std::make_unique<class searchGuard>();
}
