#include "yamlTree.h"

#include "encoding.h"
#include "regex.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace {
	constexpr std::string_view SPACES = " \t";
	// A quote opens a scalar at the start of a line's text, or after a space, a flow bracket or a comma.
	constexpr std::string_view QUOTE_OPENS_AFTER = " \t[{,";
	// What no scalar this reader takes starts with: an anchor, an alias, a tag, a reserved character.
	constexpr std::string_view UNREAD_START = "&*!|>@`";
	constexpr std::string_view NO_KEY_START = "[]{},#&*!|>%@`";
	const std::string BLOCK_TEXT = "~^([|>])([+-]?)$~";
	// The scalars read as booleans; the first group is true's.
	const std::string BOOLEAN = "~^(?:(true|True|TRUE|yes|Yes|YES|on|On|ON)|false|False|FALSE|no|No|NO|off|Off|OFF)$~";
	const std::string NULL_WORD = "~^(?:\\~|null|Null|NULL)$~";
	// What ends a plain scalar inside flow brackets, and what a colon that ends one stands before.
	constexpr std::string_view FLOW_ENDS = ",[]{}";
	constexpr std::string_view FLOW_COLON_BEFORE = " \t,]}";
	const std::string DOCUMENT_START = "~^---(?:[ \\t]|$)~";
	const std::string AFTER_QUOTED_KEY = "~^[ \\t]*:(?:[ \\t]+(.*))?$~";

	bool isQuote(char character) {
		return character == '"' || character == '\'';
	}

	// Where the quote opened at start closes, npos when it does not: '' inside single quotes is a quote, and a
	// backslash inside double quotes escapes the byte after it.
	std::size_t quoteEnd(std::string_view text, std::size_t start) {
		const char quote = text[start];
		for(std::size_t at = start + 1; at < text.size(); at++) {
			if(quote == '"' && text[at] == '\\') {
				at++;
				continue;
			}
			if(text[at] != quote) continue;
			if(quote == '\'' && at + 1 < text.size() && text[at + 1] == '\'') {
				at++;
				continue;
			}
			return at;
		}
		return text::npos;
	}

	// The text less a comment, a # at its start or after a space outside quotes, and less its trailing space.
	std::string withoutComment(const std::string& text) {
		std::size_t at = 0;
		while(at < text.size()) {
			if(isQuote(text[at]) && (at == 0 || QUOTE_OPENS_AFTER.find(text[at - 1]) != text::npos)) {
				const std::size_t end = quoteEnd(text, at);
				if(end == text::npos) return text::trimRight(text);
				at = end + 1;
				continue;
			}
			if(text[at] == '#' && (at == 0 || SPACES.find(text[at - 1]) != text::npos)) {
				return text::trimRight(text.substr(0, at));
			}
			at++;
		}
		return text::trimRight(text);
	}

	bool isItem(std::string_view text) {
		return text == "-" || text::startsWith(text, "- ") || text::startsWith(text, "-\t");
	}

	// A one-line scalar's value: the boolean a boolean word stands for, else its text.
	Json typed(const std::string& text) {
		const std::optional<regex::match> word = regex::first(BOOLEAN, text);
		if(!word) return text;
		return !(*word)[1].empty();
	}

	// A one-line scalar without quotes, which may be null as well.
	Json plainValue(const std::string& text) {
		if(regex::matches(NULL_WORD, text)) return {};
		return typed(text);
	}

	// A quoted scalar's text; nothing for a double-quoted one with an escape this reader does not know.
	std::optional<std::string> unquoted(const std::string& quoted) {
		const std::string inner = text::part(quoted, 1, -1);
		if(quoted[0] == '\'') return text::replace("''", "'", inner);
		const Json::Parsed decoded = Json::parse("\"" + text::replace("\t", "\\t", inner) + "\"");
		if(!decoded.value.isText()) return std::nullopt;
		return decoded.value.text();
	}

	struct mappingEntry {
		std::string key;
		// The text after its colon.
		std::string rest;
	};

	// Whether a colon at this place ends a scalar: the end of the text or one of these characters follows it.
	bool isColonBefore(std::string_view text, std::size_t at, std::string_view followers) {
		if(text[at] != ':') return false;
		return at + 1 == text.size() || followers.find(text[at + 1]) != text::npos;
	}

	// Nothing for text that is no mapping entry.
	std::optional<mappingEntry> entryOf(std::string_view text) {
		if(isQuote(text[0])) {
			const std::size_t end = quoteEnd(text, 0);
			if(end == text::npos) return std::nullopt;
			const std::optional<regex::match> after = regex::first(AFTER_QUOTED_KEY, text.substr(end + 1));
			const std::optional<std::string> key = unquoted(std::string(text.substr(0, end + 1)));
			if(!after || !key) return std::nullopt;
			return mappingEntry{*key, (*after)[1]};
		}
		if(NO_KEY_START.find(text[0]) != text::npos || isItem(text) || text::startsWith(text, "? ")) return std::nullopt;
		std::size_t colon = 1;
		while(colon < text.size() && !isColonBefore(text, colon, SPACES)) colon++;
		if(colon >= text.size()) return std::nullopt;
		return mappingEntry{text::trimRight(text.substr(0, colon), SPACES),
			text::trimLeft(text.substr(colon + 1), SPACES)};
	}

	// Folded text: lines joined by a space, a blank line kept as a newline. Around a line indented further than the
	// block every line break is kept as well.
	std::string folded(const Strings& texts) {
		std::string joined;
		std::size_t blankLines = 0;
		bool isFirst = true;
		bool wasIndented = false;
		for(const std::string& text : texts) {
			if(text.empty()) {
				blankLines++;
				continue;
			}
			const bool isIndented = SPACES.find(text[0]) != text::npos;
			std::size_t newlines = blankLines;
			if(!isFirst && (isIndented || wasIndented)) newlines++;
			if(!isFirst && newlines == 0) joined += ' ';
			joined += std::string(newlines, '\n') + text;
			blankLines = 0;
			isFirst = false;
			wasIndented = isIndented;
		}
		return joined;
	}

	// A list or map whose end is not read yet.
	struct openCollection {
		Json value;
		// Of a block: the indent of its lines.
		std::size_t indent = 0;
		// Of a map: the key whose value is read next.
		std::string key = "";

		void add(Json member) {
			if(value.isList()) {
				value.push(std::move(member));
			} else {
				value[key] = std::move(member);
			}
		}
	};

	// The collections around the place that is read, the innermost last. They are held here and not in a call for each,
	// so that the memory bounds how deep a file may go and not the stack.
	using openCollections = std::vector<openCollection>;

	Json closed(openCollections& open) {
		Json value = std::move(open.back().value);
		open.pop_back();
		return value;
	}

	// A flow list or map written on one line, as [a, b] or {a: 1}.
	class flowReader {
	public:
		explicit flowReader(std::string_view flow) : flow(flow) {}

		// Nothing when the text is not one whole list or map.
		std::optional<Json> read() {
			std::optional<Json> finished = node();
			while(!hasFailed && !open.empty()) {
				if(finished) addMember(std::move(*finished));
				finished = nextNode();
			}
			if(hasFailed || !text::trimmed(flow.substr(at)).empty()) return std::nullopt;
			return finished;
		}

	private:
		std::string_view flow;
		// The byte read next.
		std::size_t at = 0;
		openCollections open;
		bool hasFailed = false;

		// The next byte past any space; NUL at the end.
		char peek() {
			while(at < flow.size() && SPACES.find(flow[at]) != text::npos) at++;
			if(at >= flow.size()) return '\0';
			return flow[at];
		}

		// The scalar read next; nothing when a list or map opens there.
		std::optional<Json> node() {
			const char next = peek();
			if(next == '[') return opened(Json::list());
			if(next == '{') return opened(Json::object());
			const std::string text = scalar();
			if(hasFailed) return std::nullopt;
			if(isQuote(next)) return typed(text);
			return plainValue(text);
		}

		std::optional<Json> opened(Json empty) {
			at++;
			open.push_back({std::move(empty)});
			return std::nullopt;
		}

		// The next member of the innermost list or map, as node() gives it, or that list or map itself where it closes.
		std::optional<Json> nextNode() {
			if(hasFailed) return std::nullopt;
			if(peek() == closingBracket()) {
				at++;
				return closed(open);
			}
			if(open.back().value.isList()) return node();
			return nextValue();
		}

		std::optional<Json> nextValue() {
			openCollection& map = open.back();
			map.key = scalar();
			if(hasFailed || peek() != ':' || map.value.has(map.key)) {
				hasFailed = true;
				return std::nullopt;
			}
			at++;
			const char next = peek();
			if(next == ',' || next == '}') return Json();
			return node();
		}

		char closingBracket() const {
			if(open.back().value.isList()) return ']';
			return '}';
		}

		// After a member comes a comma, or the bracket that closes its list or map.
		void addMember(Json member) {
			open.back().add(std::move(member));
			const char next = peek();
			if(next == ',') {
				at++;
			} else if(next != closingBracket()) {
				hasFailed = true;
			}
		}

		std::string scalar() {
			if(isQuote(peek())) return quotedScalar();
			const std::size_t start = at;
			while(at < flow.size() && !endsPlainScalar()) at++;
			const std::string plain = text::trimRight(flow.substr(start, at - start));
			if(plain.empty() || UNREAD_START.find(plain[0]) != text::npos) hasFailed = true;
			return plain;
		}

		bool endsPlainScalar() const {
			return FLOW_ENDS.find(flow[at]) != text::npos || isColonBefore(flow, at, FLOW_COLON_BEFORE);
		}

		std::string quotedScalar() {
			const std::size_t end = quoteEnd(flow, at);
			if(end == text::npos) {
				hasFailed = true;
				return "";
			}
			const std::optional<std::string> value = unquoted(std::string(flow.substr(at, end - at + 1)));
			at = end + 1;
			if(!value) hasFailed = true;
			return value.value_or("");
		}
	};

	class yamlReader {
	public:
		explicit yamlReader(const std::string& text) {
			splitLines(text);
		}

		// Nothing for a file that is not read.
		std::optional<Json> read() {
			std::optional<Json> finished = Json();
			const std::size_t first = nextWithText();
			if(!hasFailed && first != NONE) finished = blockAt(first);
			while(!hasFailed && !open.empty()) {
				if(finished) open.back().add(std::move(*finished));
				finished = nextNode();
			}
			if(hasFailed || nextWithText() != NONE) return std::nullopt;
			return finished;
		}

	private:
		static constexpr std::size_t NONE = text::npos;

		struct yamlLine {
			std::size_t indent;
			// Less the indent and any comment.
			std::string text;
			// What block text is cut from.
			std::string raw;
			// How much of the text is read: the dashes before an item.
			std::size_t passed = 0;

			std::string_view unread() const { return std::string_view(text).substr(passed); }
		};

		std::vector<yamlLine> lines;
		// The line read next.
		std::size_t at = 0;
		// No line from at up to this one holds text, so that many collections that end there do not each look again.
		std::size_t blankUntil = 0;
		openCollections open;
		// The entry that showed that a mapping opens, until it is read as the first of that mapping.
		std::optional<mappingEntry> firstEntry;
		bool hasFailed = false;

		void splitLines(const std::string& text) {
			std::string whole = text::replace("\r\n", "\n", encoding::withoutMark(text));
			// The end of the last line starts no other.
			if(text::endsWith(whole, "\n")) whole.pop_back();
			bool hasSeenText = false;
			bool hasEnded = false;
			for(const std::string& raw : text::split("\n", whole)) {
				const std::size_t indent = text::leadingRun(raw, " ");
				const std::string rest = raw.substr(indent);
				std::string content = withoutComment(rest);
				const bool isUnread = hasEnded || rest[0] == '\t' || (indent == 0 && content[0] == '%');
				if(!content.empty() && isUnread) hasFailed = true;
				if(indent == 0 && regex::matches(DOCUMENT_START, content)) {
					if(hasSeenText || content != "---") hasFailed = true;
					content.clear();
				}
				if(indent == 0 && content == "...") {
					hasEnded = true;
					content.clear();
				}
				if(!content.empty()) hasSeenText = true;
				lines.push_back({indent, content, raw});
			}
		}

		std::optional<Json> failed() {
			hasFailed = true;
			return std::nullopt;
		}

		std::optional<Json> opened(Json empty, std::size_t indent) {
			open.push_back({std::move(empty), indent});
			return std::nullopt;
		}

		// The next line holding text, from the line read next.
		std::size_t nextWithText() {
			const std::size_t count = lines.size();
			blankUntil = std::max(blankUntil, at);
			while(blankUntil < count && lines[blankUntil].text.empty()) blankUntil++;
			if(blankUntil == count) return NONE;
			return blankUntil;
		}

		// The scalar on this line; nothing when a sequence or mapping opens there. The functions below answer alike.
		std::optional<Json> blockAt(std::size_t index) {
			const std::size_t indent = lines[index].indent;
			const std::string_view text = lines[index].unread();
			if(isItem(text)) return opened(Json::list(), indent);
			firstEntry = entryOf(text);
			if(firstEntry) return opened(Json::object(), indent);
			at = index + 1;
			return scalarOf(text);
		}

		// The next member of the innermost collection, or that collection itself where it ends.
		std::optional<Json> nextNode() {
			const std::size_t next = nextWithText();
			if(next == NONE) return closed(open);
			if(open.back().value.isList()) return nextItem(next);
			return nextValue(next);
		}

		std::optional<Json> nextItem(std::size_t next) {
			if(lines[next].indent != open.back().indent || !isItem(lines[next].unread())) return closed(open);
			return itemAt(next);
		}

		std::optional<Json> nextValue(std::size_t next) {
			openCollection& mapping = open.back();
			if(lines[next].indent < mapping.indent) return closed(open);
			std::optional<mappingEntry> entry = std::exchange(firstEntry, std::nullopt);
			if(!entry) entry = entryOf(lines[next].unread());
			const bool isReadable = entry && entry->key != "<<" && !mapping.value.has(entry->key);
			if(lines[next].indent > mapping.indent || !isReadable) return failed();
			at = next + 1;
			mapping.key = entry->key;
			return valueOfKey(entry->rest, mapping.indent);
		}

		// A key's value: as any value, save that the items of a list under a key may sit at the key's own indent.
		std::optional<Json> valueOfKey(std::string_view rest, std::size_t indent) {
			const std::size_t next = nextWithText();
			const bool hasItemsBelow = rest.empty() && next != NONE && lines[next].indent == indent
				&& isItem(lines[next].unread());
			if(hasItemsBelow) return opened(Json::list(), indent);
			return valueAfter(rest, indent);
		}

		// The value after a key's colon or an item's dash: the text there, or the block on the lines below it.
		std::optional<Json> valueAfter(std::string_view rest, std::size_t indent) {
			if(text::startsWith(rest, "|") || text::startsWith(rest, ">")) return blockText(rest, indent);
			if(!rest.empty()) return scalarOf(rest);
			const std::size_t next = nextWithText();
			if(next == NONE || lines[next].indent <= indent) return Json();
			return blockAt(next);
		}

		// One item of a sequence: what follows its dash, which may open a mapping or a sequence on the dash's line.
		std::optional<Json> itemAt(std::size_t index) {
			yamlLine& line = lines[index];
			const std::size_t indent = line.indent;
			const std::size_t dash = 1 + text::leadingRun(line.unread().substr(1), SPACES);
			// The dash counts as indent, so the lines of a block that opens after it line up with its first.
			line.passed += dash;
			line.indent += dash;
			const std::string_view rest = line.unread();
			at = index;
			if(isItem(rest)) return opened(Json::list(), line.indent);
			if(!rest.empty()) firstEntry = entryOf(rest);
			if(firstEntry) return opened(Json::object(), line.indent);
			at = index + 1;
			return valueAfter(rest, indent);
		}

		// Literal (|) or folded (>) text on the lines indented past indent, its final newlines kept (+), stripped (-) or
		// cut to one, as its header says.
		std::optional<Json> blockText(std::string_view header, std::size_t indent) {
			const std::optional<regex::match> found = regex::first(BLOCK_TEXT, header);
			if(!found) return failed();
			Strings texts = blockLines(indent);
			std::size_t blankLines = 0;
			while(!texts.empty() && texts.back().empty()) {
				texts.pop_back();
				blankLines++;
			}
			std::string body = text::join("\n", texts);
			if((*found)[1] == ">") body = folded(texts);
			if(!texts.empty() && (*found)[2] != "-") body += '\n';
			if((*found)[2] == "+") body += std::string(blankLines, '\n');
			return body;
		}

		// Each line less the first one's indent. A blank line is '' but for the blanks it has past that indent.
		Strings blockLines(std::size_t indent) {
			Strings texts;
			std::optional<std::size_t> textIndent;
			for(; at < lines.size(); at++) {
				const std::string& raw = lines[at].raw;
				if(text::trim(raw).empty()) {
					texts.push_back(raw.substr(std::min(textIndent.value_or(raw.size()), raw.size())));
					continue;
				}
				const std::size_t lineIndent = text::leadingRun(raw, " ");
				if(!textIndent) textIndent = lineIndent;
				if(lineIndent <= indent || lineIndent < *textIndent) break;
				texts.push_back(raw.substr(*textIndent));
			}
			return texts;
		}

		// A scalar written on one line: quoted, a flow list or map, or plain.
		std::optional<Json> scalarOf(std::string_view text) {
			if(UNREAD_START.find(text[0]) != text::npos) return failed();
			if(text[0] == '[' || text[0] == '{') {
				std::optional<Json> flow = flowReader(text).read();
				if(!flow) return failed();
				return flow;
			}
			if(!isQuote(text[0])) return plainValue(std::string(text));
			if(quoteEnd(text, 0) != text.size() - 1) return failed();
			const std::optional<std::string> inner = unquoted(std::string(text));
			if(!inner) return failed();
			return typed(*inner);
		}
	};
}

std::optional<Json> yamlTree::read(const std::string& text) {
	return yamlReader(text).read();
}
