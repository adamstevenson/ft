#include "codeFile.h"
#include "editPayload.h"
#include "fail.h"
#include "files.h"
#include "hook.h"
#include "sessionEdits.h"

namespace {
	class cleanCodeLint : public hook {
	public:
		std::string name() const override { return "cleanCodeLint"; }
		std::string purpose() const override {
			return "checks one house style in what an edit wrote: tabs, lowerCamelCase, no ternary";
		}
		hookPlace place() const override { return {.event = "PostToolUse", .matcher = hookPlace::FT_EDITS}; }

		void answer(const hookCall& call) const override {
			const std::string session = call.session();
			if(!call.isEdit() || session.empty() || call.wroteNothing()) return;
			const editPayload payload(call);
			if(!payload.touchesCode()) return;
			std::vector<sessionEdits::judgedEdit> judged;
			for(const auto& [path, edit] : payload.files()) {
				if(codeFile(path).isCode()) judged.push_back({path, edit, houseStyle::in(path, edit.written)});
			}
			report(judged);
			if(sessionEdits(session).add(judged)) return;
			fail("the edit cannot be noted, so cleanCodeGate does not know of it: " + files::lastProblem());
		}

	private:
		static void report(const std::vector<sessionEdits::judgedEdit>& judged) {
			Strings mustFix;
			Strings worthALook;
			for(const auto& [path, edit, found] : judged) {
				for(const houseStyle::finding& each : found) {
					if(each.isMustFix) {
						mustFix.push_back(each.words(path));
					} else {
						worthALook.push_back(each.words(path));
					}
				}
			}
			if(mustFix.empty() && worthALook.empty()) return;
			std::string words = "house style in the text you just wrote:\n";
			if(!mustFix.empty()) {
				words += "\nMUST FIX - the done-gate holds the turn open for these, except after a small edit of one "
					"file:\n" + houseStyle::listed(mustFix);
			}
			if(!worthALook.empty()) {
				words += "\nWorth a look, not blocking (check them; a string or a neighbor's convention can make these "
					"wrong):\n" + houseStyle::listed(worthALook);
			}
			hookCall::addContext(words);
		}
	};
}

std::unique_ptr<hook> hookKinds::cleanCodeLint() {
	return std::make_unique<class cleanCodeLint>();
}
