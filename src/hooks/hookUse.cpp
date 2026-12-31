#include "hookUse.h"

#include "bashReading.h"
#include "files.h"
#include "process.h"
#include "regex.h"
#include "shellWords.h"

#include <algorithm>

namespace {
	// A command and those in its words, which are read again for each eval or shell around them: twice as often with every
	// level. What is beyond that many is taken for other work.
	constexpr int MOST_TEXTS = 100;

	// What stands around the call of a hook without doing any work of its own, and runs none of the words it is given.
	const Strings HELPING = {"", "cd", "exit", "true", "false", ":", "test", "[", "[[", "set", "export", "fi", "}",
		"tee", "cat", "echo", "printf", "command", "type", "which", "hash"};
	// Work that runs none of them either.
	const Strings MENTIONING = {"logger", "grep"};

	// A command may name the program with its folder.
	bool isSameWord(const std::string& word, const std::string& known) {
		return word == known || files::nameOf(word) == known;
	}

	// Whether the word is what the call runs, directly or as the script of a php.
	bool isRunBy(const bashReading& reading, const shellCall& call, const Strings& words, std::size_t index) {
		if(index == call.program) return true;
		if(index < call.program || !regex::matches(R"(~^php[\d.]*\z~)", reading.programOf(call))) return false;
		const auto first = words.begin();
		return std::all_of(first + static_cast<std::ptrdiff_t>(call.program) + 1, first + static_cast<std::ptrdiff_t>(index),
			[](const std::string& word) { return text::startsWith(word, "-"); });
	}

	// The command that a call hands to a shell, with eval or with -c, '' for none.
	std::string innerCommand(const bashReading& reading, const shellCall& call) {
		const Strings words = reading.valuesOf(call);
		const auto arguments = words.begin() + static_cast<std::ptrdiff_t>(call.program);
		if(reading.programOf(call) == "eval") return text::join(" ", Strings(arguments + 1, words.end()));
		if(!reading.isShell(call)) return "";
		auto given = std::find_if(arguments, words.end(),
			[](const std::string& word) { return regex::matches("~^-[a-z]*c\\z~", word); });
		if(given != words.end()) given++;
		if(given != words.end() && *given == "--") given++;
		if(given == words.end()) return "";
		return *given;
	}

	bool isNoFile(std::string_view path) {
		return regex::matches(R"(~^(["']?)/dev/(?:null|stdout|stderr|tty)\1\z~)", path);
	}

	bool isWritingFile(const bashReading& reading, const shellCall& call) {
		const auto isFile = [&](const textSpan& path) { return !isNoFile(reading.textOf(path)); };
		if(std::ranges::any_of(call.filesWritten, isFile)) return true;
		if(reading.programOf(call) != "tee") return false;
		const std::size_t count = call.words.size();
		for(std::size_t index = call.program + 1; index < count; index++) {
			const std::string_view word = reading.wordOf(call, index);
			if(!text::startsWith(word, "-") && !isNoFile(word)) return true;
		}
		return false;
	}

	// Whether its program only stands around the hook, or is a $(...) that is a call of its own.
	bool isHelping(const bashReading& reading, const shellCall& call) {
		const std::string_view program = reading.wordOf(call, call.program);
		if(text::startsWith(program, "$(") || text::startsWith(program, "`")) return true;
		return text::isOneOf(files::nameOf(std::string(program)), HELPING);
	}

	// '' for a place that only a shell could tell.
	std::string pathOf(const std::string& written) {
		std::string path = written;
		for(const std::string home : {"~/", "$HOME/", "${HOME}/"}) {
			if(!text::startsWith(written, home)) continue;
			path = process::environmentValue("HOME") + "/" + written.substr(home.size());
			break;
		}
		const bool isRelative = text::contains(path, "/") && !text::startsWith(path, "/");
		if(isRelative || regex::matches("~[$`]~", path)) return "";
		return path;
	}

	// A path with the links in its folder followed, but not the last one.
	std::string placeOf(const std::string& path) {
		const std::string folder = files::folderOf(path);
		return files::resolved(folder).value_or(folder) + "/" + files::nameOf(path);
	}
}

hookUse hookUse::of(const std::string& command, const Strings& known) {
	hookUse use;
	use.read(command, known);
	return use;
}

void hookUse::read(const std::string& command, const Strings& known) {
	if(textsRead == MOST_TEXTS) {
		doesMore = true;
		return;
	}
	textsRead++;
	const bashReading reading(command);
	if(!reading.isWhole()) doesMore = true;
	for(const shellCall& call : reading.calls()) {
		if(isWritingFile(reading, call)) doesMore = true;
		const std::string inner = innerCommand(reading, call);
		if(!inner.empty()) {
			read(inner, known);
		} else if(!isHelping(reading, call)) {
			note(reading, call, known);
		}
	}
}

void hookUse::note(const bashReading& reading, const shellCall& call, const Strings& known) {
	const Strings values = reading.valuesOf(call);
	const bool isMention = text::isOneOf(reading.programOf(call), MENTIONING);
	for(const std::string& line : known) {
		const auto found = std::ranges::search(values, shellWords::of(line).words, isSameWord);
		if(found.empty() || isMention) continue;
		const bool isBehindProgram = text::startsWith(line, " ");
		auto program = found.begin();
		if(isBehindProgram && program != values.begin()) program--;
		runsOne = true;
		if(!isRunBy(reading, call, values, static_cast<std::size_t>(program - values.begin()))) doesMore = true;
		programs.push_back(*program);
		const auto first = values.begin() + static_cast<std::ptrdiff_t>(call.program);
		if(words.empty()) words = Strings(std::min(first, program), values.end());
		return;
	}
	doesMore = true;
}

std::string calledProgram::missing(const std::string& written) {
	const std::string path = pathOf(written);
	if(path.empty() || !process::find(path).empty()) return "";
	return path;
}

bool calledProgram::isOf(const std::string& written, const Strings& paths) {
	const std::string path = pathOf(written);
	if(path.empty()) return false;
	const std::string found = process::find(path);
	const bool hasItsName = std::ranges::any_of(paths,
		[&](const std::string& own) { return files::nameOf(own) == files::nameOf(path); });
	if(found.empty() || !hasItsName) return true;
	const std::string place = placeOf(found);
	if(files::resolved(found) == placeOf(paths.front())) return true;
	return std::ranges::any_of(paths, [&](const std::string& own) { return placeOf(own) == place; });
}
