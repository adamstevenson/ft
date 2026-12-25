#include "codeReview.h"
#include "editedParts.h"
#include "files.h"
#include "hook.h"
#include "houseStyle.h"
#include "sessionChecks.h"
#include "sessionEdits.h"
#include "skipLog.h"

namespace {
	// One file with fewer changed lines is not worth a review: a gate that charges a typo ten seconds gets switched off.
	constexpr long long SMALL_EDIT_LINES = 10;
	// A review that can never be satisfied must not hang a session.
	constexpr long long MOST_HOLDS = 3;

	const std::string LOG_NAME = "clean-code-gate-skips.log";

	// Only the change being shipped is gated, not a probe in /tmp.
	orderedMap<std::string, long long> ownFiles(const hookCall& call, const orderedMap<std::string, long long>& touched) {
		orderedMap<std::string, long long> kept;
		for(const auto& [path, lines] : touched) {
			if(call.isBelowFolder(path)) kept[path] = lines;
		}
		return kept;
	}

	bool isSmall(const orderedMap<std::string, long long>& touched) {
		return touched.size() == 1 && touched.begin()->second < SMALL_EDIT_LINES;
	}

	// A file as the reviewer is shown it, with an empty body when there is nothing to show.
	codeReview::chunk chunkOf(const std::string& path, const std::string& written) {
		const std::string content = files::read(path).value_or("");
		if(content.size() <= codeReview::WHOLE_FILE_LIMIT) return {path + " (the whole file)", content};
		return {path + " (parts of the file)", editedParts::of(content, written)};
	}

	std::vector<codeReview::chunk> chunksOf(const Strings& paths, const sessionEdits& edits) {
		std::vector<codeReview::chunk> chunks;
		for(const std::string& path : paths) {
			// One that the turn wrote and then deleted has nothing left to review.
			if(!files::isFile(path)) continue;
			const std::string written = edits.writtenInto(path);
			const codeReview::chunk chunk = chunkOf(path, written);
			if(!text::trim(chunk.body).empty()) {
				chunks.push_back(chunk);
			} else if(!text::trim(written).empty()) {
				skipLog(LOG_NAME).add("unreviewed", path);
			}
		}
		return chunks;
	}

	void hold(sessionEdits& edits, const std::string& reason) {
		if(edits.countHold() <= MOST_HOLDS) {
			hookCall::holdTurn(reason);
			return;
		}
		skipLog(LOG_NAME).add("gave up after " + std::to_string(MOST_HOLDS) + " holds",
			text::join(" ", edits.touched().keys()));
		edits.clear();
	}

	// A review when a turn ends, since no single edit knows that it is the last. What the linter found is answered
	// without a model: it is mechanical, and there is nothing to argue.
	class cleanCodeGate : public hook {
	public:
		std::string name() const override { return "cleanCodeGate"; }
		std::string purpose() const override {
			return "holds the end of a turn for that style, then for a model's review of the code";
		}
		hookPlace place() const override { return {.event = "Stop", .seconds = codeReview::HOOK_SECONDS}; }

		void answer(const hookCall& call) const override {
			const std::string session = call.session();
			// While its tests fail, a review would be spent on code that is about to change.
			if(session.empty() || sessionChecks(session).isFailing()) return;
			sessionEdits edits(session);
			const orderedMap<std::string, long long> touched = ownFiles(call, edits.touched());
			if(touched.size() == 0 || isSmall(touched)) {
				edits.clear();
				return;
			}
			const Strings mustFix = edits.mustFix(touched.keys());
			if(!mustFix.empty()) {
				hold(edits, "The house style is not clean in what this turn wrote:\n\n" + houseStyle::listed(mustFix)
					+ "\nFix these before answering. They are mechanical, so there is nothing to weigh up.");
				return;
			}
			review(edits, chunksOf(touched.keys(), edits));
		}

	private:
		// A review that could not run is recorded and let go. Holding on its own timeouts is what got a gate deleted before.
		static void review(sessionEdits& edits, const std::vector<codeReview::chunk>& chunks) {
			const codeReview::outcome result = codeReview::of(chunks);
			if(result.isBlocked) {
				hold(edits, "The Review Pass found problems in the code this turn touched:\n\n" + result.findings
					+ "\n\nAnswer each one - fix it, or state plainly why it stands - then finish.");
				return;
			}
			if(!result.unreviewed.empty()) skipLog(LOG_NAME).add("unreviewed", text::join(" ", result.unreviewed));
			edits.clear();
		}
	};
}

std::unique_ptr<hook> hookKinds::cleanCodeGate() {
	return std::make_unique<class cleanCodeGate>();
}
