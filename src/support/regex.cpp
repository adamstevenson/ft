#define PCRE2_CODE_UNIT_WIDTH 8
#include "regex.h"

#include "encoding.h"
#include "fail.h"
#include "process.h"

#include <pcre2.h>

#include <algorithm>
#include <memory>
#include <mutex>
#include <unordered_map>

namespace {
	constexpr uint32_t MOST_STEPS = 1000000;
	constexpr uint32_t MOST_DEPTH = 100000;
	constexpr std::size_t JIT_STACK_START = 32 * 1024;
	// A repeated group takes about 24 bytes of stack a round, so (?:[^"\\]|\\.)* over a text of 1 MB takes 24 MB. Only what
	// is used takes memory, but where the address space is held short, a stack this size may be refused.
	constexpr std::size_t JIT_STACK_MOST = 32 * 1024 * 1024;
	constexpr std::size_t JIT_STACK_FALLBACK = 1024 * 1024;

	constexpr std::size_t MACHINE_CODE_FROM = 16 * 1024;
	// What starting a match costs beside the bytes it reads.
	constexpr std::size_t CALL_COST_BYTES = 64;
	// A compiled pattern takes about 17 KB. The server compiles every filter a caller writes, so they do not all stay.
	constexpr std::size_t MOST_COMPILED = 500;

	const std::string NO_TEXT;
	// Each thread has its own, as it has its own compiled patterns and matches.
	thread_local bool gaveUp = false;

	// While PCRE makes or frees machine code, which it does under a lock that all threads share.
	using machineCodeHeld = std::lock_guard<std::recursive_mutex>;

	struct codeRelease {
		void operator()(pcre2_code* code) const {
			const machineCodeHeld held(process::sharedState());
			pcre2_code_free(code);
		}
	};

	struct dataRelease {
		void operator()(pcre2_match_data* data) const { pcre2_match_data_free(data); }
	};

	struct contextRelease {
		void operator()(pcre2_match_context* context) const { pcre2_match_context_free(context); }
	};

	struct stackRelease {
		void operator()(pcre2_jit_stack* stack) const { pcre2_jit_stack_free(stack); }
	};

	struct compiledPattern {
		std::unique_ptr<pcre2_code, codeRelease> code;
		std::unique_ptr<pcre2_match_data, dataRelease> data;
		// Nothing for a pattern that names no group.
		std::shared_ptr<const std::map<std::string, std::size_t>> names;
		uint32_t groupCount = 0;
		bool readsCharacters = false;
		bool takesStrayBytes = false;
		// The same pattern read with bytes, which finds the same in ASCII, and sooner. Only for one with C and without u.
		std::unique_ptr<compiledPattern> forAscii;
		// What the pattern has been run over since it was compiled, until it is worth machine code.
		mutable std::size_t bytesRead = 0;
		mutable bool isMachineCode = false;
		std::string problem;
	};

	struct writtenPattern {
		std::string body;
		uint32_t options = 0;
		bool takesStrayBytes = false;
		std::string problem;
	};

	constexpr char STRAY_BYTES = 'C';

	uint32_t optionFor(char modifier) {
		if(modifier == 'i') return PCRE2_CASELESS;
		if(modifier == 'm') return PCRE2_MULTILINE;
		if(modifier == 's') return PCRE2_DOTALL;
		if(modifier == 'x') return PCRE2_EXTENDED;
		if(modifier == 'A') return PCRE2_ANCHORED;
		if(modifier == 'D') return PCRE2_DOLLAR_ENDONLY;
		if(modifier == 'U') return PCRE2_UNGREEDY;
		if(modifier == 'u') return PCRE2_UTF | PCRE2_UCP;
		if(modifier == STRAY_BYTES) return PCRE2_UTF;
		return 0;
	}

	writtenPattern readPattern(const std::string& pattern) {
		writtenPattern written;
		const std::size_t close = pattern.rfind(pattern.substr(0, 1));
		if(pattern.empty() || close == 0) {
			written.problem = "No ending delimiter";
			return written;
		}
		written.body = pattern.substr(1, close - 1);
		for(const char modifier : pattern.substr(close + 1)) {
			const uint32_t option = optionFor(modifier);
			if(option == 0) written.problem = std::string("Unknown modifier '") + modifier + "'";
			written.options |= option;
			if(modifier == STRAY_BYTES) written.takesStrayBytes = true;
		}
		return written;
	}

	void readNames(compiledPattern& compiled) {
		uint32_t nameCount = 0;
		uint32_t entrySize = 0;
		PCRE2_SPTR table = nullptr;
		pcre2_pattern_info(compiled.code.get(), PCRE2_INFO_NAMECOUNT, &nameCount);
		if(nameCount == 0) return;
		std::map<std::string, std::size_t> names;
		pcre2_pattern_info(compiled.code.get(), PCRE2_INFO_NAMEENTRYSIZE, &entrySize);
		pcre2_pattern_info(compiled.code.get(), PCRE2_INFO_NAMETABLE, &table);
		for(uint32_t entry = 0; entry < nameCount; entry++) {
			const PCRE2_SPTR at = table + entry * entrySize;
			const std::size_t number = static_cast<std::size_t>((at[0] << 8) | at[1]);
			names[reinterpret_cast<const char*>(at + 2)] = number;
		}
		compiled.names = std::make_shared<const std::map<std::string, std::size_t>>(std::move(names));
	}

	pcre2_match_context* matchContext() {
		thread_local std::unique_ptr<pcre2_jit_stack, stackRelease> stack;
		thread_local std::unique_ptr<pcre2_match_context, contextRelease> context;
		if(context) return context.get();
		stack.reset(pcre2_jit_stack_create(JIT_STACK_START, JIT_STACK_MOST, nullptr));
		if(!stack) stack.reset(pcre2_jit_stack_create(JIT_STACK_START, JIT_STACK_FALLBACK, nullptr));
		context.reset(pcre2_match_context_create(nullptr));
		pcre2_set_match_limit(context.get(), MOST_STEPS);
		pcre2_set_depth_limit(context.get(), MOST_DEPTH);
		pcre2_jit_stack_assign(context.get(), nullptr, stack.get());
		return context.get();
	}

	compiledPattern compiledAs(const writtenPattern& written) {
		compiledPattern compiled;
		compiled.problem = written.problem;
		if(!compiled.problem.empty()) return compiled;
		int errorCode = 0;
		PCRE2_SIZE errorOffset = 0;
		compiled.code.reset(pcre2_compile(reinterpret_cast<PCRE2_SPTR>(written.body.data()),
			written.body.size(), written.options,
			&errorCode, &errorOffset, nullptr));
		if(!compiled.code) {
			PCRE2_UCHAR reason[256];
			pcre2_get_error_message(errorCode, reason, sizeof(reason));
			compiled.problem = "Compilation failed: " + std::string(reinterpret_cast<char*>(reason)) + " at offset "
				+ std::to_string(errorOffset);
			return compiled;
		}
		compiled.data.reset(pcre2_match_data_create_from_pattern(compiled.code.get(), nullptr));
		pcre2_pattern_info(compiled.code.get(), PCRE2_INFO_CAPTURECOUNT, &compiled.groupCount);
		compiled.readsCharacters = (written.options & PCRE2_UTF) != 0;
		compiled.takesStrayBytes = written.takesStrayBytes;
		readNames(compiled);
		return compiled;
	}

	compiledPattern compile(const std::string& pattern) {
		writtenPattern written = readPattern(pattern);
		compiledPattern compiled = compiledAs(written);
		if(!compiled.problem.empty() || !written.takesStrayBytes || (written.options & PCRE2_UCP) != 0) return compiled;
		written.options &= ~static_cast<uint32_t>(PCRE2_UTF);
		written.takesStrayBytes = false;
		compiledPattern forAscii = compiledAs(written);
		if(forAscii.problem.empty()) compiled.forAscii = std::make_unique<compiledPattern>(std::move(forAscii));
		return compiled;
	}

	// What it answers holds until a pattern not seen before is asked for.
	const compiledPattern& compiledFor(const std::string& pattern) {
		thread_local std::unordered_map<std::string, compiledPattern> cache;
		// A loop over lines asks for one pattern again and again, and to compare it costs less than to hash it.
		thread_local const std::pair<const std::string, compiledPattern>* last = nullptr;
		if(last != nullptr && last->first == pattern) return last->second;
		auto found = cache.find(pattern);
		if(found == cache.end()) {
			if(cache.size() >= MOST_COMPILED) cache.clear();
			found = cache.emplace(pattern, compile(pattern)).first;
		}
		last = &*found;
		return last->second;
	}

	const compiledPattern& usable(const std::string& pattern) {
		const compiledPattern& compiled = compiledFor(pattern);
		if(!compiled.problem.empty()) fail("bad pattern " + pattern + ": " + compiled.problem);
		return compiled;
	}

	const compiledPattern& usableOn(const std::string& pattern, std::string_view subject) {
		const compiledPattern& compiled = usable(pattern);
		if(compiled.forAscii && encoding::isAscii(subject)) return *compiled.forAscii;
		return compiled;
	}

	void makeMachineCode(const compiledPattern& compiled) {
		const machineCodeHeld held(process::sharedState());
		pcre2_jit_compile(compiled.code.get(), PCRE2_JIT_COMPLETE);
		compiled.isMachineCode = true;
	}

	// Machine code runs many times faster and takes about as long to make as reading a few KB without it.
	void hastenOnceBusy(const compiledPattern& compiled, std::size_t bytes) {
		if(compiled.isMachineCode) return;
		compiled.bytesRead += bytes + CALL_COST_BYTES;
		if(compiled.bytesRead >= MACHINE_CODE_FROM) makeMachineCode(compiled);
	}

	// A text as PCRE is given it. PCRE reads no text as characters that is not UTF-8 throughout, so a byte that belongs to
	// no character stands in it as one of the private use characters, which \w, \d and \s leave out as they do the byte.
	class subjectText {
	public:
		subjectText(const compiledPattern& compiled, std::string_view given) : given(given) {
			if(compiled.takesStrayBytes && !encoding::isUtf8(given)) mend();
		}

		std::string_view text() const {
			if(strays.empty()) return given;
			return mended;
		}

		std::size_t placeInText(std::size_t offset) const {
			const auto passed = std::ranges::lower_bound(strays, offset) - strays.begin();
			return offset + static_cast<std::size_t>(passed) * ADDED_BYTES;
		}

		// Puts the places PCRE found in terms of the text given.
		void restorePlaces(const compiledPattern& compiled) const {
			if(strays.empty()) return;
			PCRE2_SIZE* offsets = pcre2_get_ovector_pointer(compiled.data.get());
			const std::size_t count = std::size_t{2} * (compiled.groupCount + 1);
			for(std::size_t index = 0; index < count; index++) {
				if(offsets[index] != PCRE2_UNSET) offsets[index] = placeInGiven(offsets[index]);
			}
		}

	private:
		// U+10FF00 and the byte: four bytes in place of one.
		static constexpr char32_t STANDING_FOR_BYTES = 0x10FF00;
		static constexpr std::size_t ADDED_BYTES = 3;

		std::string_view given;
		std::string mended;
		// Where the bytes that belong to no character are in the text given.
		std::vector<std::size_t> strays;

		void mend() {
			std::size_t at = 0;
			while(at < given.size()) {
				const std::size_t length = encoding::characterLength(given, at);
				if(length == 0) {
					strays.push_back(at);
					mended += encoding::characterFor(STANDING_FOR_BYTES + static_cast<unsigned char>(given[at]));
					at++;
					continue;
				}
				mended += given.substr(at, length);
				at += length;
			}
		}

		std::size_t placeInGiven(std::size_t offset) const {
			std::size_t passed = 0;
			std::size_t end = strays.size();
			while(passed < end) {
				const std::size_t middle = (passed + end) / 2;
				if(strays[middle] + middle * ADDED_BYTES < offset) {
					passed = middle + 1;
				} else {
					end = middle;
				}
			}
			return offset - passed * ADDED_BYTES;
		}
	};

	int resultFrom(const compiledPattern& compiled, std::string_view subject, std::size_t from, uint32_t options) {
		const char* start = subject.data();
		if(start == nullptr) start = "";
		return pcre2_match(compiled.code.get(), reinterpret_cast<PCRE2_SPTR>(start), subject.size(), from, options,
			compiled.data.get(), matchContext());
	}

	// Whether the pattern matches at or after from; the match is then in compiled.data. Machine code gets further
	// within the limits on steps and depth, so a match given up without it is tried with it: the answer must not
	// depend on how much was read before.
	bool runFrom(const compiledPattern& compiled, const subjectText& given, std::size_t from, uint32_t options) {
		const std::string_view subject = given.text();
		if(compiled.takesStrayBytes) options |= PCRE2_NO_UTF_CHECK;
		from = given.placeInText(from);
		hastenOnceBusy(compiled, subject.size() - from);
		int found = resultFrom(compiled, subject, from, options);
		if(!compiled.isMachineCode && (found == PCRE2_ERROR_MATCHLIMIT || found == PCRE2_ERROR_DEPTHLIMIT)) {
			makeMachineCode(compiled);
			found = resultFrom(compiled, subject, from, options);
		}
		if(found < 0 && found != PCRE2_ERROR_NOMATCH) gaveUp = true;
		if(found > 0) given.restorePlaces(compiled);
		return found > 0;
	}

	regex::match taken(const compiledPattern& compiled, std::string_view subject) {
		regex::match match;
		const PCRE2_SIZE* offsets = pcre2_get_ovector_pointer(compiled.data.get());
		match.groups.resize(compiled.groupCount + 1);
		for(std::size_t number = 0; number <= compiled.groupCount; number++) {
			const PCRE2_SIZE start = offsets[number * 2];
			if(start == PCRE2_UNSET) continue;
			match.groups[number].text = std::string(subject.substr(start, offsets[number * 2 + 1] - start));
			match.groups[number].offset = static_cast<long long>(start);
		}
		match.names = compiled.names;
		return match;
	}

	std::size_t characterLength(const compiledPattern& compiled, std::string_view subject, std::size_t at) {
		if(!compiled.readsCharacters) return 1;
		return std::max<std::size_t>(encoding::characterLength(subject, at), 1);
	}

	// Every match in order. visit answers whether to go on. After an empty match the same place is tried
	// for a match that is not empty before moving on, as Perl does. PCRE checks that the whole subject is UTF-8 on
	// every call it is not told to skip that on, and once is enough.
	void eachMatch(const compiledPattern& compiled, std::string_view subject, const std::function<bool()>& visit,
		std::size_t from = 0) {
		const subjectText searched(compiled, subject);
		uint32_t options = 0;
		while(from <= subject.size()) {
			if(!runFrom(compiled, searched, from, options)) {
				if((options & PCRE2_ANCHORED) == 0 || from >= subject.size()) return;
				from += characterLength(compiled, subject, from);
				options = PCRE2_NO_UTF_CHECK;
				continue;
			}
			const PCRE2_SIZE* offsets = pcre2_get_ovector_pointer(compiled.data.get());
			const PCRE2_SIZE start = offsets[0];
			const PCRE2_SIZE end = offsets[1];
			if(!visit()) return;
			options = PCRE2_NO_UTF_CHECK;
			if(end == start) options |= PCRE2_NOTEMPTY_ATSTART | PCRE2_ANCHORED;
			from = end;
		}
	}

	struct matchedSpan {
		std::size_t start;
		std::size_t end;
	};

	matchedSpan spanOf(const compiledPattern& compiled) {
		const PCRE2_SIZE* offsets = pcre2_get_ovector_pointer(compiled.data.get());
		return matchedSpan{offsets[0], offsets[1]};
	}

	bool isDigitAt(const std::string& text, std::size_t at) {
		return at < text.size() && text[at] >= '0' && text[at] <= '9';
	}

	// A template cut into literal text and group numbers, read once per replace.
	struct templatePart {
		std::string literal;
		int group = -1;
	};

	std::vector<templatePart> readTemplate(const std::string& with) {
		std::vector<templatePart> parts(1);
		const std::size_t size = with.size();
		std::size_t at = 0;
		while(at < size) {
			const char character = with[at];
			if(character == '\\' && at + 1 < size && (with[at + 1] == '\\' || with[at + 1] == '$')) {
				parts.back().literal += with[at + 1];
				at += 2;
				continue;
			}
			const bool opensGroup = character == '\\' || character == '$';
			std::size_t digitAt = at + 1;
			const bool isBraced = character == '$' && digitAt < size && with[digitAt] == '{';
			if(isBraced) digitAt++;
			if(!opensGroup || !isDigitAt(with, digitAt)) {
				parts.back().literal += character;
				at++;
				continue;
			}
			std::size_t end = digitAt + 1;
			if(isDigitAt(with, end)) end++;
			if(isBraced && (end >= size || with[end] != '}')) {
				parts.back().literal += character;
				at++;
				continue;
			}
			templatePart reference;
			reference.group = std::atoi(with.substr(digitAt, end - digitAt).c_str());
			parts.push_back(reference);
			parts.emplace_back();
			at = end;
			if(isBraced) at++;
		}
		return parts;
	}

	void addExpanded(std::string& result, const std::vector<templatePart>& parts, const compiledPattern& compiled,
		std::string_view subject) {
		const PCRE2_SIZE* offsets = pcre2_get_ovector_pointer(compiled.data.get());
		for(const templatePart& part : parts) {
			result += part.literal;
			if(part.group < 0 || static_cast<uint32_t>(part.group) > compiled.groupCount) continue;
			const PCRE2_SIZE start = offsets[part.group * 2];
			if(start == PCRE2_UNSET) continue;
			result += subject.substr(start, offsets[part.group * 2 + 1] - start);
		}
	}
}

const std::string& regex::match::operator[](std::size_t number) const {
	if(number >= groups.size()) return NO_TEXT;
	return groups[number].text;
}

const std::string& regex::match::named(const std::string& name) const {
	if(!names) return NO_TEXT;
	const auto found = names->find(name);
	if(found == names->end()) return NO_TEXT;
	return (*this)[found->second];
}

bool regex::match::has(std::size_t number) const {
	return number < groups.size() && groups[number].offset >= 0;
}

bool regex::matches(const std::string& pattern, std::string_view subject) {
	gaveUp = false;
	const compiledPattern& compiled = usableOn(pattern, subject);
	return runFrom(compiled, subjectText(compiled, subject), 0, 0);
}

std::optional<regex::match> regex::first(const std::string& pattern, std::string_view subject, std::size_t from) {
	gaveUp = false;
	const compiledPattern& compiled = usableOn(pattern, subject);
	if(!runFrom(compiled, subjectText(compiled, subject), from, 0)) return std::nullopt;
	return taken(compiled, subject);
}

bool regex::find(const std::string& pattern, std::string_view subject,
	std::vector<std::string_view>& groups, std::size_t from) {
	gaveUp = false;
	groups.clear();
	const compiledPattern& compiled = usableOn(pattern, subject);
	if(!runFrom(compiled, subjectText(compiled, subject), from, 0)) return false;
	groups.resize(compiled.groupCount + 1);
	const PCRE2_SIZE* offsets = pcre2_get_ovector_pointer(compiled.data.get());
	for(std::size_t number = 0; number <= compiled.groupCount; number++) {
		const PCRE2_SIZE start = offsets[number * 2];
		if(start != PCRE2_UNSET) groups[number] = subject.substr(start, offsets[number * 2 + 1] - start);
	}
	return true;
}

std::vector<regex::match> regex::all(const std::string& pattern, std::string_view subject) {
	gaveUp = false;
	std::vector<match> found;
	const compiledPattern& compiled = usableOn(pattern, subject);
	eachMatch(compiled, subject, [&]() {
		found.push_back(taken(compiled, subject));
		return true;
	});
	if(gaveUp) found.clear();
	return found;
}

void regex::eachSpan(const std::string& pattern, std::string_view subject,
	const std::function<bool(std::size_t start, std::size_t end)>& visit) {
	gaveUp = false;
	const compiledPattern& compiled = usableOn(pattern, subject);
	eachMatch(compiled, subject, [&]() {
		const matchedSpan span = spanOf(compiled);
		return visit(span.start, span.end);
	});
}

long long regex::count(const std::string& pattern, std::string_view subject) {
	gaveUp = false;
	long long found = 0;
	eachMatch(usableOn(pattern, subject), subject, [&]() {
		found++;
		return true;
	});
	return found;
}

std::string regex::replace(const std::string& pattern, const std::string& with, std::string_view subject,
	long long limit, long long* count) {
	gaveUp = false;
	const compiledPattern& compiled = usableOn(pattern, subject);
	const std::vector<templatePart> parts = readTemplate(with);
	std::string result;
	std::size_t copied = 0;
	long long replaced = 0;
	if(limit != 0) {
		eachMatch(compiled, subject, [&]() {
			const matchedSpan span = spanOf(compiled);
			result += subject.substr(copied, span.start - copied);
			addExpanded(result, parts, compiled, subject);
			copied = span.end;
			replaced++;
			return limit < 0 || replaced < limit;
		});
	}
	result += subject.substr(copied);
	if(count != nullptr) *count = replaced;
	return result;
}

void regex::eachSubstitution(const std::string& pattern, const std::string& with, std::string_view subject,
	const std::function<bool(substitution)>& visit, std::size_t from) {
	gaveUp = false;
	const compiledPattern& compiled = usableOn(pattern, subject);
	std::vector<templatePart> parts;
	eachMatch(compiled, subject, [&]() {
		if(parts.empty()) parts = readTemplate(with);
		const matchedSpan span = spanOf(compiled);
		const std::size_t start = std::min<std::size_t>(pcre2_get_startchar(compiled.data.get()), span.start);
		substitution made{span.start, span.end - span.start, "", span.start - start};
		addExpanded(made.replacement, parts, compiled, subject);
		return visit(std::move(made));
	}, from);
}

std::string regex::replaceEach(const std::string& pattern, const std::function<std::string(const match&)>& with,
	std::string_view subject) {
	std::string result;
	std::size_t copied = 0;
	for(const match& found : all(pattern, subject)) {
		result += subject.substr(copied, static_cast<std::size_t>(found.offset()) - copied);
		result += with(found);
		copied = found.end();
	}
	result += subject.substr(copied);
	return result;
}

Strings regex::split(const std::string& pattern, std::string_view subject, long long limit, bool keepEmpty) {
	gaveUp = false;
	const compiledPattern& compiled = usableOn(pattern, subject);
	Strings pieces;
	std::size_t from = 0;
	eachMatch(compiled, subject, [&]() {
		if(limit > 0 && static_cast<long long>(pieces.size()) + 1 >= limit) return false;
		const matchedSpan span = spanOf(compiled);
		if(keepEmpty || span.start > from) pieces.emplace_back(subject.substr(from, span.start - from));
		from = span.end;
		return true;
	});
	if(keepEmpty || from < subject.size()) pieces.emplace_back(subject.substr(from));
	return pieces;
}

Strings regex::kept(const std::string& pattern, const Strings& texts) {
	Strings chosen;
	for(const std::string& text : texts) {
		if(matches(pattern, text)) chosen.push_back(text);
	}
	return chosen;
}

Strings regex::dropped(const std::string& pattern, const Strings& texts) {
	Strings chosen;
	for(const std::string& text : texts) {
		if(!matches(pattern, text)) chosen.push_back(text);
	}
	return chosen;
}

std::string regex::quoted(std::string_view text) {
	constexpr std::string_view special = ".\\+*?[^]$(){}=!<>|:-#/~";
	std::string escaped;
	for(const char character : text) {
		if(character == '\0') {
			escaped += "\\000";
			continue;
		}
		if(character != '/' && special.find(character) != text::npos) escaped += '\\';
		escaped += character;
	}
	return escaped;
}

std::string regex::problem(const std::string& pattern) {
	return compiledFor(pattern).problem;
}

bool regex::lastFailed() {
	return gaveUp;
}

int regex::groupCount(const std::string& pattern) {
	return static_cast<int>(usable(pattern).groupCount);
}

bool regex::canMatchEmpty(const std::string& pattern) {
	uint32_t canBeEmpty = 0;
	pcre2_pattern_info(usable(pattern).code.get(), PCRE2_INFO_MATCHEMPTY, &canBeEmpty);
	return canBeEmpty != 0;
}
