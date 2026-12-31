#include "routedCalls.h"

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
	// The parameter that takes several values, with commas between them.
	const std::string LISTED = "include";
	// What grep, given none of -E, -P and -F, reads in another way than a PCRE: escapes and operators, a * at the start,
	// and a $ before the end or a ^ after the start, unless escaped or in brackets, which are characters there.
	const std::string BASIC_ONLY = R"re(~\\[+?{}()|<>\d]|(?<!\\)[+?{}()|]|^\^?\*)re"
		R"re(|^\^?+(?:\\.|\[\^?\]?(?:\[:\w+:\]|[^\]])*+\]|[^\\[$^])*+(?:\$(?!\z)|\^)~s)re";
	// The start or the end of a word as grep -E writes it, which a PCRE reads as the bare < or >.
	const std::string WORD_MARK = R"re(~^(?:\\[^<>]|[^\\])*+\\[<>]~)re";

	class callReader {
	public:
		callReader(const toolForm& form, const Strings& arguments) : form(form), arguments(arguments) {}

		std::string call() {
			const std::size_t count = arguments.size();
			for(at = 0; at < count; at++) {
				if(!take(arguments[at])) return "";
			}
			if(!addPlain()) return "";
			for(const auto& [name, written] : parameters) words.push_back(name + "=" + written);
			return text::join(" ", words);
		}

	private:
		const toolForm& form;
		const Strings& arguments;
		std::size_t at = 0;
		Strings words = {form.tool};
		// Each as the call writes its value.
		orderedMap<std::string, std::string> parameters;
		Strings listed;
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
			if(parameter == LISTED) {
				if(!text::isOneOf(value, listed)) listed.push_back(value);
				parameters[parameter] = Json(text::join(",", listed)).plain();
				return true;
			}
			if(parameter == "newer") value = value.substr(1) + "d";
			if(text::isOneOf(parameter, NUMBERS)) return give(parameter, value);
			return give(parameter, Json(value).plain());
		}

		// Whether the parameter has this value alone, as a call takes each once.
		bool give(const std::string& parameter, const std::string& written) {
			const std::string* earlier = parameters.find(parameter);
			if(earlier != nullptr) return *earlier == written;
			parameters[parameter] = written;
			return true;
		}

		bool addLetters(const std::string& letters, const std::string& word) {
			if(letters.empty() || text::startsWith(word, "--")) return false;
			for(const char letter : letters) {
				const std::string* added = form.letters.find(std::string(1, letter));
				if(added == nullptr) return false;
				if(added->empty()) continue;
				const std::size_t equals = added->find('=');
				if(!give(added->substr(0, equals), added->substr(equals + 1))) return false;
			}
			lettersGiven += letters;
			return true;
		}

		bool addPlain() {
			if(!form.first.empty()) {
				if(plain.empty() || readsOtherwise(plain[0])) return false;
				words.push_back(form.first + "=" + Json(plain[0]).plain());
				plain.erase(plain.begin());
			}
			if(form.list.empty()) return true;
			const bool startsHere = form.startsHere || parameters.has("recursive");
			if(plain.empty() && startsHere) plain.push_back(".");
			if(plain.empty()) return false;
			words.push_back(form.list + "=" + Json(plain).plain());
			return true;
		}

		// Whether grep, with the letters given, takes the pattern for another one than ft_grep does.
		bool readsOtherwise(const std::string& pattern) const {
			if(lettersGiven.find_first_of("PF") != text::npos) return false;
			if(text::contains(lettersGiven, "E")) return regex::matches(WORD_MARK, pattern);
			return regex::matches(BASIC_ONLY, pattern);
		}
	};
}

std::string routedCalls::callFor(const std::string& program, const Strings& arguments) {
	const toolForm* form = FORMS.find(program);
	if(form == nullptr) return "";
	return callReader(*form, arguments).call();
}
