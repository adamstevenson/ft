#include "codeFile.h"
#include "editPayload.h"
#include "files.h"
#include "hook.h"
#include "hookMemory.h"
#include "hookSettings.h"
#include "process.h"

namespace {
	// Below this an edit is too small for the share of comments to mean anything.
	constexpr long long LEAST_COMMENT_LINES = 6;
	// The names of the two in the memory of a session.
	const std::string COMMENT_VOLUME = "comment_volume";
	const std::string REVIEW_PASS = "review_pass";

	std::string reviewReminder() {
		return "First code edit this session. Before calling this change done, re-read the whole file you touched - "
			"not just the lines you typed - and run this Review Pass. Look for:\n" + hookSettings::reviewPass()
			+ "State any rule you broke on purpose and why; a ticked box is not a review.";
	}

	codeFile::lineCounts countsOf(const editPayload& payload) {
		codeFile::lineCounts total;
		for(const auto& [path, edit] : payload.files()) {
			const codeFile file(path);
			if(!file.isCode()) continue;
			const codeFile::lineCounts counts = file.countsOf(edit.written);
			total.comment += counts.comment;
			total.code += counts.code;
		}
		return total;
	}

	std::string commentVolume(const codeFile::lineCounts& counts) {
		return "That edit is mostly comment - " + std::to_string(counts.comment) + " comment lines to "
			+ std::to_string(counts.code) + " of code. A comment is a failure to express intent in code, and investigation "
			"narrative (why this was broken, what it used to do, which callers were wrong) belongs in the commit message rather "
			"than the source, where it goes stale the moment someone edits around it. Keep the comments that explain a "
			"non-obvious WHY; cut the ones that retell the diff.";
	}

	class cleanCodeNudge : public hook {
	public:
		std::string name() const override { return "cleanCodeNudge"; }
		std::string purpose() const override { return "reminds the model once of the Review Pass, and of too many comments"; }
		hookPlace place() const override { return {.event = "PostToolUse", .matcher = hookPlace::FT_EDITS}; }

		void answer(const hookCall& call) const override {
			const std::string session = call.session();
			if(!call.isEdit() || session.empty() || call.wroteNothing()) return;
			const editPayload payload(call);
			if(!payload.touchesCode()) return;
			const codeFile::lineCounts counts = countsOf(payload);
			const std::string advice = newAdvice(counts, session);
			if(advice == COMMENT_VOLUME) hookCall::addContext(commentVolume(counts));
			if(advice == REVIEW_PASS) hookCall::addContext(reviewReminder());
		}

	private:
		// Which advice the session has not had yet, which it has from then on; '' for none.
		std::string newAdvice(const codeFile::lineCounts& counts, const std::string& session) const {
			const bool isMostlyComment = counts.comment >= LEAST_COMMENT_LINES && counts.comment >= counts.code;
			std::string advice;
			const bool isKept = hookMemory::temporary("cleancode-nudge", session).change([&](Json& state) {
				const Strings fired = state["fired"].texts();
				if(!text::isOneOf(REVIEW_PASS, fired)) advice = REVIEW_PASS;
				if(isMostlyComment && !text::isOneOf(COMMENT_VOLUME, fired)) advice = COMMENT_VOLUME;
				if(!advice.empty()) state["fired"].push(advice);
			});
			if(isKept) return advice;
			console::err(name() + ": what it said cannot be noted, so it says it again: " + files::lastProblem()
				+ "\n");
			return advice;
		}
	};
}

std::unique_ptr<hook> hookKinds::cleanCodeNudge() {
	return std::make_unique<class cleanCodeNudge>();
}
