#pragma once
#include "json.h"
#include "text.h"

#include <optional>
#include <string>
#include <vector>

// An independent review of code, run by both gates. The whole change goes to one session, so that a test, a caller or a
// definition in one file is in view while the code in another is judged. It runs on Haiku: what the gates are there to
// catch (a comment that is not true any more, dead code, a change without a test) needs no dearer model, and a slow
// gate is one that gets switched off.
class codeReview {
public:
	// Up to this many bytes a file is reviewed whole, since an orphaned method or a comment that is not true any more only
	// shows in the file.
	static constexpr long long WHOLE_FILE_LIMIT = 12000;
	// What a hook that asks for one needs, which is more than the review itself may take.
	static constexpr int HOOK_SECONDS = 240;

	struct chunk {
		std::string label;
		std::string body;
	};

	struct outcome {
		bool isBlocked = false;
		// What it found, when it blocks.
		std::string findings;
		// Every file, when the review did not run. That is no pass: the caller decides what it means.
		Strings unreviewed;
	};

	static outcome of(const std::vector<chunk>& chunks);

	// A line as the reviewer is shown it: one that is longer is cut, and says by how much.
	static std::string clippedLine(const std::string& line, std::size_t most);

private:
	// The reply's review; nothing for text, an error, or a verdict that is neither PASS nor BLOCK.
	static std::optional<Json> reviewIn(const std::string& reply);
};
