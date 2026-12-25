#include "routedCalls.h"

#include "givenValue.h"
#include "json.h"
#include "orderedMap.h"
#include "regex.h"

#include <optional>

namespace {
	using Counterparts = orderedMap<std::string, std::string>;

	// A program's options as its ft tool takes them.
	struct toolForm {
		std::string tool;
		// One-letter options, each with what it adds to the call; '' for what the tool does unasked.
		Counterparts letters;
		// Options with a value, each with the parameter that takes it; '' for one whose answer the tool gives unasked.
		Counterparts valued;
		// The parameter that the first plain word fills, '' for none, and the list that the others fill.
		std::string first;
		std::string list;
		// Whether no path means the folder it runs in.
		bool startsHere = false;
	};

	const orderedMap<std::string, toolForm> FORMS = {
		{"ls", {"ft_ls", {{"l", ""}, {"a", ""}, {"A", ""}, {"h", ""}, {"1", ""}, {"R", "recursive=true"},
			{"t", "sort=\"time\""}, {"S", "sort=\"size\""}}, {}, "", "paths", true}},
		{"grep", {"ft_grep", {{"n", ""}, {"H", ""}, {"E", ""}, {"P", ""}, {"F", "fixed=true"}, {"i", "ignore_case=true"},
			{"r", "recursive=true"}, {"R", "recursive=true"}, {"l", "files_only=true"}, {"c", "count=true"},
			{"v", "invert=true"}, {"w", "word=true"}, {"o", "only_matching=true"}},
			{{"-C", "context"}, {"--include", "include"}}, "pattern", "files"}},
		{"find", {"ft_find", {}, {{"-name", "name"}, {"-iname", "iname"}, {"-type", "type"}, {"-size", "size"},
			{"-maxdepth", "depth"}, {"-mtime", "newer"}}, "", "paths", true}},
		{"stat", {"ft_stat", {}, {{"-c", ""}, {"--format", ""}}, "", "paths"}},
		{"ps", {"ft_ps", {{"a", ""}, {"u", ""}, {"x", ""}, {"w", ""}, {"e", ""}, {"f", ""}, {"A", ""}},
			{{"-p", "pid"}, {"-o", ""}, {"-C", "pattern"}}, "", ""}},
	};

	// The parameters whose values the two write differently or as numbers, with the values both mean alike.
	const orderedMap<std::string, std::string> PLAIN_VALUES = {
		{"context", "~^\\d+$~"}, {"depth", "~^\\d+$~"}, {"pid", "~^\\d+$~"},
		{"type", "~^[fdl]$~"}, {"size", "~^[+-]?\\d+[ckMG]$~"}, {"newer", "~^-\\d+$~"},
	};
	const Strings NUMBERS = {"context", "depth", "pid"};
	// What grep, given none of -E, -P and -F, reads in another way than a PCRE.
	const std::string BASIC_ONLY = R"re(~\\[+?{}()|<>\d]|(?<!\\)[+?{}()|]~)re";

	class callReader {
	public:
		callReader(const toolForm& form, const Strings& arguments) : form(form), arguments(arguments) {}

		std::string call() {
			const std::size_t count = arguments.size();
			for(at = 0; at < count; at++) {
				if(!take(arguments[at])) return "";
			}
			if(!addPlain()) return "";
			givenValue::append(words, givenValue::distinct(parameters));
			return text::join(" ", words);
		}

	private:
		const toolForm& form;
		const Strings& arguments;
		std::size_t at = 0;
		Strings words = {form.tool};
		Strings parameters;
		Strings plain;
		std::string lettersGiven;

		bool take(const std::string& word) {
			const std::string option = word.substr(0, word.find('='));
			const std::string* parameter = form.valued.find(option);
			if(parameter != nullptr) return addValue(*parameter, word, option);
			if(text::startsWith(word, "-") || form.list.empty()) return addLetters(text::trimLeft(word, "-"), word);
			plain.push_back(word);
			return true;
		}

		bool addValue(const std::string& parameter, const std::string& word, const std::string& option) {
			std::string value;
			if(word != option) {
				value = word.substr(option.size() + 1);
			} else {
				at++;
				if(at == arguments.size()) return false;
				value = arguments[at];
			}
			if(parameter.empty()) return true;
			const std::string* shape = PLAIN_VALUES.find(parameter);
			if(shape != nullptr && !regex::matches(*shape, value)) return false;
			if(parameter == "newer") value = value.substr(1) + "d";
			std::string written = Json(value).plain();
			if(text::isOneOf(parameter, NUMBERS)) written = value;
			parameters.push_back(parameter + "=" + written);
			return true;
		}

		bool addLetters(const std::string& letters, const std::string& word) {
			if(letters.empty() || text::startsWith(word, "--")) return false;
			for(const char letter : letters) {
				const std::string* added = form.letters.find(std::string(1, letter));
				if(added == nullptr) return false;
				if(!added->empty()) parameters.push_back(*added);
			}
			lettersGiven += letters;
			return true;
		}

		bool addPlain() {
			if(!form.first.empty()) {
				if(plain.empty() || isBasic(plain[0])) return false;
				words.push_back(form.first + "=" + Json(plain[0]).plain());
				plain.erase(plain.begin());
			}
			if(form.list.empty()) return true;
			const bool startsHere = form.startsHere || text::isOneOf("recursive=true", parameters);
			if(plain.empty() && startsHere) plain.push_back(".");
			if(plain.empty()) return false;
			words.push_back(form.list + "=" + Json(plain).plain());
			return true;
		}

		bool isBasic(const std::string& pattern) const {
			return lettersGiven.find_first_of("EPF") == text::npos && regex::matches(BASIC_ONLY, pattern);
		}
	};
}

std::string routedCalls::callFor(const std::string& program, const Strings& arguments) {
	const toolForm* form = FORMS.find(program);
	if(form == nullptr) return "";
	return callReader(*form, arguments).call();
}
