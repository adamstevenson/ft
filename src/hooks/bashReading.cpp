#include "bashReading.h"

#include "files.h"
#include "regex.h"
#include "shellWords.h"

#include <algorithm>

namespace {
	// Texts for a shell in a text for a shell: those further in are taken for plain text, as each level is read again.
	constexpr int MOST_LEVELS = 20;

	// The most Linux takes for a path. A $(...) in place of a program may be far longer, and holds others like it, so
	// that looking through each of them would take seconds.
	constexpr std::size_t LONGEST_PATH = 4096;

	const Strings SHELLS = {"sh", "bash", "dash", "zsh", "ksh"};
	// Programs that hand their input to one in a container, as in docker exec -i web bash.
	const Strings CONTAINERS = {"docker", "podman", "kubectl"};

	// Programs that run the one after their own options, with the options that take the next word as their value. One
	// whose value is optional, such as xargs --replace, only takes it behind a =.
	const std::unordered_map<std::string, bashReading::valuedOptions>& wrappers() {
		static const std::unordered_map<std::string, bashReading::valuedOptions> VALUED = {
			{"env", {"uCa", {"--unset", "--chdir", "--argv0"}}},
			{"sudo", {"ughpCDrtUTR", {"--user", "--group", "--host", "--prompt", "--close-from", "--chdir", "--role",
				"--type", "--other-user", "--command-timeout", "--chroot"}}},
			{"nohup", {}}, {"exec", {"a", {}}}, {"command", {}}, {"setsid", {}},
			{"nice", {"n", {"--adjustment"}}},
			{"ionice", {"cn", {"--class", "--classdata"}}},
			{"stdbuf", {"ioe", {"--input", "--output", "--error"}}},
			{"xargs", {"IndPLasE", {"--arg-file", "--delimiter", "--max-args", "--max-procs", "--max-chars",
				"--process-slot-var"}}},
			{"sshpass", {"pfdP", {}}},
			{"timeout", {"ks", {"--kill-after", "--signal"}}},
			{"time", {"fo", {"--format", "--output"}}},
		};
		return VALUED;
	}

	std::string_view asPath(std::string_view word) {
		if(word.size() > LONGEST_PATH) return "";
		return word;
	}

	// Whether the word after the option is its value, as in -u me and --user me, and not in -ume or --user=me.
	bool takesNextWord(std::string_view option, const bashReading::valuedOptions& valued) {
		if(text::startsWith(option, "--")) return text::isOneOf(option, valued.names);
		return option.find_first_of(valued.letters) == option.size() - 1;
	}

	// A pattern goes over the whole word, which may hold all other calls, so it is left for the few with a subscript.
	bool isAssignment(std::string_view word) {
		static constexpr std::string_view NAME_LETTERS =
			"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_";
		const std::size_t end = word.find_first_not_of(NAME_LETTERS);
		if(end == 0 || end == std::string_view::npos) return false;
		const std::string_view rest = word.substr(end);
		if(text::startsWith(rest, "[")) return regex::matches(R"(~^\w+\[[^\]]*\]\+?=~)", word);
		return text::startsWith(rest, "=") || text::startsWith(rest, "+=");
	}

	// Whether a shell is handed the text just as it stands between these quotes.
	bool isLiteral(std::string_view text) {
		return text.find_first_of("$`\\") == std::string_view::npos;
	}
}

bashReading::bashReading(const std::string& command) : command(command) {
	bashScanner scanner(this->command, parts);
	scanner.readCommands({.start = 0, .end = this->command.size()});
	outermostCalls = parts.calls.size();
	readInnerTexts(scanner);
	const std::size_t count = parts.hereDocs.size();
	for(std::size_t index = 0; index < count; index++) {
		hereDocsByOffset.emplace(parts.hereDocs[index].opener.start, index);
	}
}

std::string_view bashReading::wordOf(const shellCall& call, std::size_t index) const {
	if(index >= call.words.size()) return "";
	return textOf(call.words[index]);
}

std::size_t bashReading::wordAt(const shellCall& call, std::size_t offset) const {
	const auto behind = std::ranges::upper_bound(call.words, offset, {}, &textSpan::start);
	if(behind == call.words.begin() || offset >= std::prev(behind)->end) return call.words.size();
	return static_cast<std::size_t>(std::prev(behind) - call.words.begin());
}

Strings bashReading::valuesOf(const shellCall& call) const {
	Strings values;
	for(const textSpan& word : call.words) {
		values.push_back(text::join(" ", shellWords::of(std::string(textOf(word))).words));
	}
	return values;
}

std::size_t bashReading::programIndexOf(const shellCall& call) const {
	std::size_t index = 0;
	const std::size_t count = call.words.size();
	while(index < count) {
		const std::string_view word = wordOf(call, index);
		const auto wrapper = wrappers().find(files::nameOf(std::string(asPath(word))));
		// command -v only tells what the name behind it is.
		if(word == "command" && regex::matches("~^-p?[vV]~", wordOf(call, index + 1))) return index;
		if(word == "function") {
			index = std::min(index + 2, count);
		} else if(wrapper != wrappers().end()) {
			index = behindOptions(call, index + 1, wrapper->second);
			const bool hasDuration = wrapper->first == "timeout" && index < count;
			if(hasDuration) index++;
		} else if(bashScanner::isReserved(word) || isAssignment(word)) {
			index++;
		} else {
			return index;
		}
	}
	return count;
}

std::size_t bashReading::behindOptions(const shellCall& call, std::size_t index, const valuedOptions& valued) const {
	while(text::startsWith(wordOf(call, index), "-")) {
		const std::string_view option = wordOf(call, index);
		index++;
		if(option == "--") break;
		if(takesNextWord(option, valued)) index++;
	}
	return std::min(index, call.words.size());
}

std::string_view bashReading::programWordOf(const shellCall& call) const {
	return asPath(wordOf(call, call.program));
}

std::string bashReading::programOf(const shellCall& call) const {
	return files::nameOf(std::string(programWordOf(call)));
}

bool bashReading::isShell(const shellCall& call) const {
	return text::isOneOf(programOf(call), SHELLS);
}

std::vector<textSpan> bashReading::textsForShells() const {
	std::vector<textSpan> texts;
	for(std::size_t index = 0; index < outermostCalls; index++) {
		const shellCall& call = parts.calls[index];
		const std::size_t word = shellTextIndex(call);
		if(word < call.words.size()) texts.push_back(call.words[word]);
	}
	return texts;
}

std::optional<hereDoc> bashReading::hereDocAt(std::size_t offset) const {
	const auto found = hereDocsByOffset.find(offset);
	if(found == hereDocsByOffset.end()) return std::nullopt;
	return parts.hereDocs[found->second];
}

void bashReading::readInnerTexts(bashScanner& scanner) {
	std::size_t callsRead = 0;
	for(int level = 0; level <= MOST_LEVELS; level++) {
		const std::size_t calls = parts.calls.size();
		if(callsRead == calls) return;
		for(std::size_t index = callsRead; index < calls; index++) {
			parts.calls[index].program = programIndexOf(parts.calls[index]);
		}
		for(; callsRead < calls && level < MOST_LEVELS; callsRead++) {
			readShellWord(scanner, callsRead);
			readHereDocsOf(scanner, callsRead);
		}
	}
	parts.isWhole = false;
}

// The index of the '...' in sh -c '...', the number of the words for a call without one.
std::size_t bashReading::shellTextIndex(const shellCall& call) const {
	const std::size_t count = call.words.size();
	if(!call.isWhole || !isShell(call)) return count;
	std::size_t index = call.program + 1;
	while(index < count && !regex::matches("~^-[a-z]*c$~", wordOf(call, index))) index++;
	return std::min(index + 1, count);
}

void bashReading::readShellWord(bashScanner& scanner, std::size_t callIndex) const {
	const shellCall& call = parts.calls[callIndex];
	const std::size_t index = shellTextIndex(call);
	const std::string_view word = wordOf(call, index);
	if(word.size() < 2) return;
	const std::string_view inner = word.substr(1, word.size() - 2);
	const bool isSingle = regex::matches("~^'[^']*+'\\z~", word);
	const bool isDouble = regex::matches("~^\"[^\"]*+\"\\z~", word) && isLiteral(inner);
	if(!isSingle && !isDouble) return;
	const textSpan span = call.words[index];
	scanner.readCommands({.start = span.start + 1, .end = span.end - 1});
}

void bashReading::readHereDocsOf(bashScanner& scanner, std::size_t callIndex) const {
	const std::vector<std::size_t> hereDocs = parts.calls[callIndex].hereDocs;
	if(hereDocs.empty()) return;
	const bool isRun = isInputRunByShell(parts.calls[callIndex]);
	for(const std::size_t index : hereDocs) {
		const hereDoc read = parts.hereDocs[index];
		if(!read.isEnded) continue;
		if(isRun && (read.isQuoted || isLiteral(textOf(read.text)))) {
			scanner.readCommands(read.text);
		} else if(!read.isQuoted) {
			scanner.readRunsOf(index);
		}
	}
}

bool bashReading::isInputRunByShell(const shellCall& call) const {
	const std::string program = programOf(call);
	if(text::isOneOf(program, SHELLS)) return true;
	if(program == "cat") return call.next && isShell(parts.calls[*call.next]);
	return text::isOneOf(program, CONTAINERS) && std::ranges::any_of(call.words,
		[&](const textSpan& word) { return text::isOneOf(textOf(word), SHELLS); });
}
