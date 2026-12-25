#include "partIndent.h"

#include "lineIndent.h"
#include "text.h"
#include "wording.h"

namespace {
	constexpr std::string_view BLANKS = lineIndent::BLANKS;
	constexpr std::size_t LINE_CLIP = 40;

	std::string_view firstLine(std::string_view text) {
		return text.substr(0, text.find('\n'));
	}

	std::string_view indentOf(std::string_view text) {
		return text.substr(0, text::leadingRun(text, BLANKS));
	}

	std::string quotedStart(std::string_view line) {
		return "'" + utf8Text::clipped(line.substr(text::leadingRun(line, BLANKS)), LINE_CLIP) + "'";
	}

	// "'}' with 2" for the first line below the first that has fewer blanks than given, '' for none.
	std::string shallowerBelow(std::string_view replacement, std::size_t blanks) {
		std::size_t start = replacement.find('\n');
		while(start != text::npos) {
			const std::string_view line = firstLine(replacement.substr(start + 1));
			const std::size_t typed = text::leadingRun(line, BLANKS);
			if(typed < line.size() && typed < blanks) return quotedStart(line) + " with " + std::to_string(typed);
			start = replacement.find('\n', start + 1);
		}
		return "";
	}
}

// Measured: Haiku 4.5, in four runs, gave two tabs for a line of three and counted the lines it added from there: a
// loop's body landed level with the loop, and told so afterwards it wrote the same again. An anchor with none of the
// indentation left it out on purpose, and one of several lines matched the rest of them whole.
std::string partIndent::refusal(const std::string& content, const textEdit& edit) {
	const std::string_view kept = lineIndent::before(content, edit.offset).value_or("");
	const std::string_view anchor = std::string_view(content).substr(edit.offset, edit.length);
	const std::size_t anchored = text::leadingRun(anchor, BLANKS);
	if(kept.empty() || anchored == 0 || text::contains(anchor, "\n")) return "";
	if(indentOf(edit.replacement) != indentOf(anchor)) return "";
	const std::size_t had = kept.size() + anchored;
	const std::string shallower = shallowerBelow(edit.replacement, had);
	if(shallower.empty()) return "";
	return "the anchor gives " + std::to_string(anchored) + " characters of indentation where the line "
		+ quotedStart(anchor) + " has " + std::to_string(had)
		+ ", and the replacement adds lines further out than that line (" + shallower
		+ "). Give the anchor and the replacement's first line all " + std::to_string(had)
		+ ", and count the indentation of the lines below from there";
}

// Measured: Sonnet 5 typed three tabs in the anchor and four in the replacement for a line of four, which got five.
std::string partIndent::words(const std::string& content, const textEdit& edit) {
	const std::string_view kept = lineIndent::before(content, edit.offset).value_or("");
	if(kept.empty()) return "";
	const std::string_view anchor = firstLine(std::string_view(content).substr(edit.offset, edit.length));
	const std::string_view replacement = firstLine(edit.replacement);
	const std::size_t anchored = text::leadingRun(anchor, BLANKS);
	const std::size_t typed = text::leadingRun(replacement, BLANKS);
	if(indentOf(anchor) == indentOf(replacement)) return "";
	if(anchored == anchor.size() || typed == replacement.size()) return "";
	return "the anchor began inside the indentation of '" + utf8Text::clipped(anchor.substr(anchored), LINE_CLIP)
		+ "': the line had " + std::to_string(kept.size() + anchored) + " characters of it, the anchor held only "
		+ std::to_string(anchored) + ", and with the replacement's " + std::to_string(typed) + " the line now has "
		+ std::to_string(kept.size() + typed) + "; if that is not meant, put the line's indentation right";
}
