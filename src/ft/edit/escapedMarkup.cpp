#include "escapedMarkup.h"

#include "encoding.h"
#include "regex.h"
#include "text.h"

namespace {
	const std::string ESCAPED_START = "~^\\s*&lt;(?:\\?|!doctype)~i";
	const std::string BARE_AMPERSAND = "~&(?!#?\\w+;)~";
	// What only a text whose own ampersands were escaped has: && or a reference in code, an entity of the text itself.
	const std::string ESCAPED_AMPERSAND = "~&amp;(?:&amp;|\\$|#?\\w+;)~";
}

std::optional<std::string> escapedMarkup::decoded(const std::string& content) {
	if(!regex::matches(ESCAPED_START, encoding::withoutMark(content))) return std::nullopt;
	if(!text::contains(content, "&lt;") || !text::contains(content, "&gt;")) return std::nullopt;
	if(content.find_first_of("<>") != text::npos) return std::nullopt;
	std::string plain = text::replace("&gt;", ">", text::replace("&lt;", "<", content));
	// An &amp; or &quot; may be the page's own when only the angle brackets were escaped.
	if(regex::matches(BARE_AMPERSAND, content) || !regex::matches(ESCAPED_AMPERSAND, content)) return plain;
	plain = text::replace("&#39;", "'", text::replace("&quot;", "\"", plain));
	return text::replace("&amp;", "&", plain);
}
