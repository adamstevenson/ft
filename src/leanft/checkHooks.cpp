#include "checkHooks.h"

#include "editPayload.h"
#include "files.h"
#include "pastedJson.h"
#include "process.h"
#include "sessionChecks.h"

#include <algorithm>

namespace {
	constexpr long long MOST_HOLDS = 3;
	// Longer than a check may take, so that it is leanft that ends one and says so.
	constexpr int HOOK_SECONDS = projectCheck::MOST_SECONDS + 30;

	// ft_replace takes a list of files or a single one.
	Strings filesChangedBy(const hookCall& call) {
		if(call.isEdit()) return editPayload(call).files().keys();
		const Json given = pastedJson::orDecoded(call.input()["files"]);
		if(given.isText()) return {call.placed(given.text())};
		Strings changed;
		for(const std::string& file : given.texts()) changed.push_back(call.placed(file));
		return changed;
	}

	class checkHook : public hook {
	public:
		checkHook(const std::string& given, projectCheck::rights allowed) : given(given), allowed(allowed) {}

	protected:
		std::string given;
		projectCheck::rights allowed;

		// Of the session, or of the helper it is called in, whose edits and holds are its own.
		static sessionChecks checksOf(const hookCall& call) {
			if(call.helper().empty()) return sessionChecks(call.session());
			return sessionChecks(call.session() + "-" + call.helper());
		}

		// The session is told of a helper's edit too, as its own turn ends after it.
		[[nodiscard]] static bool noteEdit(const hookCall& call, bool isInside) {
			const bool isNoted = checksOf(call).noteEdit(isInside);
			const bool isNotedOfSession = sessionChecks(call.session()).noteEdit(isInside);
			return isNoted && isNotedOfSession;
		}
	};

	// The check only speaks for the folder it is in. An edit elsewhere is told so, in place of a green light from tests
	// that never touched it.
	class autoCheck : public checkHook {
	public:
		using checkHook::checkHook;

		std::string name() const override { return "autoCheck"; }
		std::string purpose() const override {
			return "runs the project's tests after each edit by ft_batch, ft_write or ft_replace";
		}
		hookPlace place() const override {
			return {.event = "PostToolUse", .matcher = hookPlace::FT_CHANGES, .seconds = HOOK_SECONDS,
				.message = "auto-check"};
		}

		void answer(const hookCall& call) const override {
			const projectCheck check(call.folder(), given, allowed);
			const bool isChange = call.isEdit() || call.isReplacement();
			if(!isChange || call.wroteNothing() || !check.exists()) return;
			const Strings edited = filesChangedBy(call);
			const bool isInside = edited.empty()
				|| std::ranges::any_of(edited, [&](const std::string& path) { return call.isBelowFolder(path); });
			if(!call.session().empty() && !noteEdit(call, isInside)) {
				console::err(name() + ": the edit cannot be noted, so doneGate does not know of it: "
					+ files::lastProblem() + "\n");
			}
			const std::string obstacle = check.obstacle();
			if(!isInside) {
				hookCall::addContext("check: skipped, as the edited files are outside the working directory ("
					+ call.folder() + ") and " + given + " there says nothing about them");
			} else if(!obstacle.empty()) {
				hookCall::addContext("check: " + given + " was not run: " + obstacle);
			} else {
				hookCall::addContext("check: " + check.run().text);
			}
		}
	};

	class doneGate : public checkHook {
	public:
		using checkHook::checkHook;

		std::string name() const override { return "doneGate"; }
		std::string purpose() const override {
			return "runs them when a turn ends, and holds it while they fail, at most " + std::to_string(MOST_HOLDS)
				+ " times in a row";
		}
		hookPlace place() const override {
			return {.event = "Stop", .seconds = HOOK_SECONDS, .message = "done-gate"};
		}

		void answer(const hookCall& call) const override {
			// Without a session the holds cannot be counted, and a turn could be held for ever.
			if(call.session().empty()) return;
			// The files are the helper's until then, and may be half done.
			if(call.isAwaitingHelper()) return;
			const projectCheck check(call.folder(), given, allowed);
			const sessionChecks checks = checksOf(call);
			if(!check.exists() || !check.obstacle().empty() || checks.onlyEditedOutside()) return;
			const projectCheck::outcome result = check.run();
			if(result.hasPassed) {
				checks.clearHolds();
				return;
			}
			if(checks.holds() >= MOST_HOLDS) return;
			checks.countHold();
			hookCall::holdTurn("The tests do not pass:\n" + result.text
				+ "\nThe task is not complete until they do. Continue, then answer.");
		}
	};
}

std::unique_ptr<hook> checkHooks::autoCheck(const std::string& given, projectCheck::rights allowed) {
	return std::make_unique<class autoCheck>(given, allowed);
}

std::unique_ptr<hook> checkHooks::doneGate(const std::string& given, projectCheck::rights allowed) {
	return std::make_unique<class doneGate>(given, allowed);
}
