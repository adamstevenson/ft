#include "structuredDiff.h"

#include "encoding.h"
#include "envSettings.h"
#include "ftReport.h"
#include "inexactNumbers.h"
#include "iniText.h"
#include "jsonDocument.h"
#include "jsonPath.h"
#include "leafWalk.h"
#include "regex.h"
#include "wording.h"
#include "yamlTree.h"

#include <algorithm>
#include <map>
#include <span>

namespace {
	using leaf = structuredDiff::leaf;

	constexpr std::size_t LEAVES_SHOWN = 50;
	constexpr std::size_t VALUE_CLIP = 80;
	constexpr std::size_t NOTE_CLIP = 40;
	// A text diff of more lines than this many times the lines its changed leaves take is mostly formatting.
	constexpr std::size_t FORMATTING_FACTOR = 2;

	// A value a note shows as written: one word, nothing a reader could take for two.
	const std::string BARE_VALUE = "~^[^\\s\"',]+$~";
	const std::string JSON_NAME = "~\\.json$~i";
	// The leaf of an INI section that sets nothing. A value is never written so, as it is text or a list.
	const std::string NO_SETTINGS = "{}";

	struct fileData {
		std::vector<leaf> leaves;
		// Whether some value is no leaf, as extension= set twice in a php.ini keeps only the last.
		bool losesValue = false;
	};

	// The data of one file. Files whose leaves do not all fit are compared as text.
	class leafCollector {
	public:
		// The count of the bytes that paths take is shared by the two files compared.
		explicit leafCollector(std::size_t& pathBytes) : pathBytes(pathBytes) {}

		void add(const std::string& path, std::string value) {
			if(!isComplete) return;
			pathBytes += path.size();
			// Every value is some text, but for one with bytes that are no characters, which JSON cannot hold.
			isComplete = !value.empty() && pathBytes <= jsonPath::MOST_PATH_BYTES;
			if(isComplete) leaves.push_back({path, std::move(value)});
		}

		std::optional<fileData> finished(bool losesValue) {
			if(!isComplete) return std::nullopt;
			return fileData{std::move(leaves), losesValue};
		}

	private:
		std::size_t& pathBytes;
		std::vector<leaf> leaves;
		bool isComplete = true;
	};

	// A format told by a file's name.
	struct namedFormat {
		std::string name;
		std::string fileName;
		std::string comment;
		std::optional<fileData> (*read)(const std::string& text, std::size_t& pathBytes);
	};

	std::optional<fileData> treeData(const Json& tree, bool losesValue, std::size_t& pathBytes) {
		leafCollector collector(pathBytes);
		leafWalk::over(tree, [&](const std::string& path, const Json& value) {
			if(path.empty()) {
				collector.add("(top)", value.plain());
			} else {
				collector.add(path, value.plain());
			}
		});
		return collector.finished(losesValue);
	}

	// A JSON object or array; nothing for text that is not one.
	std::optional<fileData> jsonData(const std::string& text, std::size_t& pathBytes) {
		const std::string trimmed = text::trimLeft(encoding::withoutMark(text), " \t\r\n");
		if(trimmed.empty() || (trimmed[0] != '{' && trimmed[0] != '[')) return std::nullopt;
		// It keeps every digit of a big number; were they rounded, two such ids would read the same.
		const jsonDocument document = jsonDocument::parse(trimmed);
		if(!document.problem().empty()) return std::nullopt;
		return treeData(document.root().copy(), document.hadRepeatedKey(), pathBytes);
	}

	std::optional<fileData> yamlData(const std::string& text, std::size_t& pathBytes) {
		// The path of a leaf cannot tell keys apart whose bytes are no characters.
		if(!encoding::isUtf8(text)) return std::nullopt;
		const std::optional<Json> tree = yamlTree::read(text);
		if(!tree) return std::nullopt;
		return treeData(*tree, false, pathBytes);
	}

	std::optional<fileData> envData(const std::string& text, std::size_t& pathBytes) {
		const std::optional<envSettings> settings = envSettings::of(text);
		if(!settings) return std::nullopt;
		leafCollector collector(pathBytes);
		for(const auto& [key, value] : settings->values) collector.add(key, value);
		return collector.finished(settings->repeatsKey);
	}

	// The section stands in brackets, as a setting outside the sections may be named a.b, which is no b of a section a.
	std::optional<fileData> iniData(const std::string& text, std::size_t& pathBytes) {
		const std::optional<iniText> file = iniText::read(text);
		if(!file) return std::nullopt;
		leafCollector collector(pathBytes);
		for(const auto& [name, value] : file->settings.fields()) {
			if(!value.isObject()) {
				collector.add(name, value.plain());
				continue;
			}
			const std::string section = "[" + name + "]";
			if(value.size() == 0) collector.add(section, NO_SETTINGS);
			for(const auto& [key, item] : value.fields()) collector.add(section + " " + key, item.plain());
		}
		return collector.finished(file->losesValue);
	}

	const std::vector<namedFormat>& namedFormats() {
		// A # at a line's start or after a space.
		static const std::string HASH_COMMENT = "~(?:^|[ \\t])#[^\\r\\n]*~m";
		static const std::vector<namedFormat> FORMATS = {
			{"INI", "~\\.ini$~i", "~[;#][^\\r\\n]*~", iniData},
			{"YAML", "~\\.ya?ml$~i", HASH_COMMENT, yamlData},
			{".env", "~(?:^|/)\\.env(?:\\.[\\w.-]+)?$|\\.env$~i", HASH_COMMENT, envData},
		};
		return FORMATS;
	}

	// nullptr for a name that tells none.
	const namedFormat* formatNamed(const std::string& label) {
		for(const namedFormat& format : namedFormats()) {
			if(regex::matches(format.fileName, label)) return &format;
		}
		return nullptr;
	}

	// The comments of a file, sorted, so a section moved with its comments changes none.
	Strings commentsOf(const namedFormat& format, const std::string& text) {
		Strings comments;
		for(const regex::match& found : regex::all(format.comment, text)) comments.push_back(text::trim(found[0]));
		std::sort(comments.begin(), comments.end());
		return comments;
	}

	std::string shown(const std::string& encoded) {
		return utf8Text::clipped(encoded, VALUE_CLIP);
	}

	// The first of the values that LEAVES_SHOWN lines still have room for.
	template<typename Value>
	std::span<const Value> shownOf(const std::vector<Value>& values, const Strings& lines) {
		return std::span(values).first(std::min(values.size(), LEAVES_SHOWN - lines.size()));
	}
}

structuredDiff::structuredDiff(const std::string& format, std::vector<leaf> left, std::vector<leaf> right)
	: format(format) {
	std::ranges::sort(left, {}, &leaf::path);
	std::ranges::sort(right, {}, &leaf::path);
	auto leftNext = left.begin();
	auto rightNext = right.begin();
	while(leftNext != left.end() && rightNext != right.end()) {
		if(leftNext->path < rightNext->path) {
			onlyInLeft.push_back(std::move(*leftNext++));
		} else if(rightNext->path < leftNext->path) {
			onlyInRight.push_back(std::move(*rightNext++));
		} else {
			if(leftNext->value != rightNext->value) {
				changed.push_back({std::move(leftNext->path), std::move(leftNext->value), std::move(rightNext->value)});
			}
			leftNext++;
			rightNext++;
		}
	}
	std::move(leftNext, left.end(), std::back_inserter(onlyInLeft));
	std::move(rightNext, right.end(), std::back_inserter(onlyInRight));
}

std::optional<structuredDiff> structuredDiff::of(const diffSide& left, const diffSide& right) {
	std::optional<structuredDiff> diff = ofJson(left, right);
	if(!diff) diff = ofNamed(left, right);
	return diff;
}

std::optional<structuredDiff> structuredDiff::ofJson(const diffSide& left, const diffSide& right) {
	std::size_t pathBytes = 0;
	std::optional<fileData> leftData = jsonData(left.content(), pathBytes);
	if(!leftData) return std::nullopt;
	std::optional<fileData> rightData = jsonData(right.content(), pathBytes);
	if(!rightData) return std::nullopt;
	structuredDiff diff("JSON", std::move(leftData->leaves), std::move(rightData->leaves));
	diff.leavesHoldAll = !leftData->losesValue && !rightData->losesValue
		&& inexactNumbers::in(left.content()) == inexactNumbers::in(right.content());
	// The data can differ in digits, or in a value given over, that no leaf shows.
	if(!diff.leavesHoldAll && diff.differenceCount() == 0) return std::nullopt;
	return diff;
}

std::optional<structuredDiff> structuredDiff::ofNamed(const diffSide& left, const diffSide& right) {
	const namedFormat* format = formatNamed(left.label());
	if(format == nullptr || formatNamed(right.label()) != format) return std::nullopt;
	std::size_t pathBytes = 0;
	std::optional<fileData> leftData = format->read(left.content(), pathBytes);
	if(!leftData) return std::nullopt;
	std::optional<fileData> rightData = format->read(right.content(), pathBytes);
	if(!rightData) return std::nullopt;
	structuredDiff diff(format->name, std::move(leftData->leaves), std::move(rightData->leaves));
	const bool losesValue = leftData->losesValue || rightData->losesValue;
	if(losesValue && diff.differenceCount() == 0) return std::nullopt;
	diff.leavesHoldAll = !losesValue && commentsOf(*format, left.content()) == commentsOf(*format, right.content());
	return diff;
}

bool structuredDiff::readsByKey(const std::string& path) {
	return regex::matches(JSON_NAME, path) || formatNamed(path) != nullptr;
}

std::string structuredDiff::settingWords(std::size_t most) const {
	std::map<std::string_view, std::string> settings;
	for(const auto& [path, leftValue, rightValue] : changed) {
		settings[path] = jsonPath::shown(path) + " " + valueWords(leftValue) + " vs " + valueWords(rightValue);
	}
	for(const auto& [path, value] : onlyInLeft) settings[path] = "only here: " + jsonPath::shown(path);
	for(const auto& [path, value] : onlyInRight) settings[path] = "only there: " + jsonPath::shown(path);
	if(settings.empty()) return "";
	Strings listed;
	for(const auto& [path, words] : settings) listed.push_back(words);
	return quantity::of(listed.size(), "setting", "settings") + ": "
		+ briefList::of(listed, most);
}

// A leaf as a note shows it: a JSON value as JSON, since "3" and 3 differ there; a value of any other format, which
// is text, as written when it is one word, else quoted.
std::string structuredDiff::valueWords(const std::string& encoded) const {
	const Json value = Json::parse(encoded).value;
	if(format != "JSON" && value.isText() && regex::matches(BARE_VALUE, value.text())) {
		return utf8Text::clipped(value.text(), NOTE_CLIP);
	}
	return utf8Text::clipped(encoded, NOTE_CLIP);
}

bool structuredDiff::standsFor(long long lineCount) const {
	if(!leavesHoldAll || !showsEveryLeaf()) return false;
	const std::size_t leafLines = 2 * changed.size() + onlyInLeft.size() + onlyInRight.size();
	return lineCount > static_cast<long long>(FORMATTING_FACTOR * leafLines);
}

// Whether report() lists every changed leaf, none with its value cut.
bool structuredDiff::showsEveryLeaf() const {
	const auto isWhole = [](const std::string& value) { return value.size() <= VALUE_CLIP; };
	const auto isWholeLeaf = [&](const leaf& held) { return isWhole(held.value); };
	const auto areWhole = [&](const change& made) { return isWhole(made.left) && isWhole(made.right); };
	return differenceCount() <= LEAVES_SHOWN && std::all_of(onlyInLeft.begin(), onlyInLeft.end(), isWholeLeaf)
		&& std::all_of(onlyInRight.begin(), onlyInRight.end(), isWholeLeaf)
		&& std::all_of(changed.begin(), changed.end(), areWhole);
}

std::string structuredDiff::formDifferences() const {
	if(format == "JSON") return "formatting and key order";
	return "formatting, quotes, comments or key order";
}

Strings structuredDiff::leafLines(const std::string& inLeft, const std::string& inRight) const {
	Strings lines;
	for(const auto& [path, leftValue, rightValue] : shownOf(changed, lines)) {
		lines.push_back("changed " + jsonPath::shown(path) + ": " + shown(leftValue) + " -> " + shown(rightValue));
	}
	for(const auto& [path, value] : shownOf(onlyInLeft, lines)) {
		lines.push_back(inLeft + ": " + jsonPath::shown(path) + ": " + shown(value));
	}
	for(const auto& [path, value] : shownOf(onlyInRight, lines)) {
		lines.push_back(inRight + ": " + jsonPath::shown(path) + ": " + shown(value));
	}
	return lines;
}

void structuredDiff::report(const diffSide& left, const diffSide& right, const std::string& places) const {
	const std::string names = left.label() + " and " + right.label();
	const std::string inLeft = "only in " + left.label();
	const std::string inRight = "only in " + right.label();
	const std::size_t count = differenceCount();
	if(count == 0) {
		ftReport::verdict(names + " hold the same " + format + " data; only " + formDifferences() + " differ (text: "
			+ places + ")");
		return;
	}
	Strings parts;
	if(!changed.empty()) parts.push_back(std::to_string(changed.size()) + " changed");
	if(!onlyInLeft.empty()) parts.push_back(std::to_string(onlyInLeft.size()) + " " + inLeft);
	if(!onlyInRight.empty()) parts.push_back(std::to_string(onlyInRight.size()) + " " + inRight);
	ftReport::verdict(names + " differ as " + format + " data in "
		+ quantity::of(count, "leaf", "leaves")
		+ ": "
		+ text::join(", ", parts) + " (text: " + places + ")");
	if(count > LEAVES_SHOWN) ftReport::note(std::to_string(count - LEAVES_SHOWN) + " more changed leaves");
	for(const std::string& line : leafLines(inLeft, inRight)) ftReport::label("  " + line + "\n");
}
