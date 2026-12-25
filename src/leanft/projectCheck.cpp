#include "projectCheck.h"

#include "confinedCheck.h"
#include "encoding.h"
#include "fail.h"
#include "files.h"
#include "phpSandbox.h"
#include "process.h"
#include "regex.h"
#include "sandbox.h"
#include "shellWords.h"
#include "wallClock.h"

#include <algorithm>
#include <functional>
#include <optional>

namespace {
	// PHP's own timer ends first, with a readable error. The rest is for time spent outside PHP, as in a sleep.
	constexpr long long GRACE = 2;
	constexpr std::size_t MOST_LINES = 15;
	constexpr std::size_t LAST_LINES = 10;
	constexpr std::size_t LONGEST_LINE = 500;
	const std::string LARGEST_FILE = "--fsize=10485760";
	// A word with one of these may be no plain name of a program.
	const std::string SHELL_SYNTAX = "$`~*?[](){}<>|;&!";

	const std::string PHP_FAILURE =
		"~^FAIL\\b|\\b(?:Fatal error|Parse error|Warning|Notice|Deprecated|Error|Exception)\\b~";
	// What test runners and compilers write of a failure.
	const std::string ANY_FAILURE = "~\\b(?:FAIL(?:ED|URE)?|[Ff]ailed|not ok|[Ee]rror|ERROR|\\w*Error|\\w*Exception|"
		"Traceback|panic|[Aa]ssert\\w*)\\b|✕|✗|●~";

	// The beginning and the end of what a program writes, so that a loop that never ends cannot fill the memory. The
	// cause of a failure tends to stand in the one, and the summary in the other.
	class cappedText {
	public:
		void add(std::string_view bytes) {
			const std::size_t taken = std::min(bytes.size(), PART_LIMIT - beginning.size());
			beginning += bytes.substr(0, taken);
			ending += bytes.substr(taken);
			if(ending.size() > 2 * PART_LIMIT) dropMiddle();
		}

		std::string text() {
			if(ending.size() > PART_LIMIT) dropMiddle();
			if(cut == 0) return beginning + ending;
			return beginning + "\n...output cut here, " + std::to_string(cut) + " more bytes...\n" + ending;
		}

	private:
		static constexpr std::size_t PART_LIMIT = 10000;
		std::string beginning;
		std::string ending;
		std::size_t cut = 0;

		void dropMiddle() {
			const std::size_t dropped = ending.size() - PART_LIMIT;
			ending.erase(0, dropped);
			cut += dropped;
		}
	};

	Strings failingLines(const Strings& lines, const std::string& failure) {
		Strings kept;
		std::size_t dropped = 0;
		bool isInFailure = false;
		for(const std::string& line : lines) {
			const bool isDetail = isInFailure && line.find_first_of(" \t") == 0 && !text::trim(line).empty();
			isInFailure = isDetail || regex::matches(failure, line);
			if(!isInFailure) continue;
			if(kept.size() < MOST_LINES) {
				kept.push_back(line);
			} else {
				dropped++;
			}
		}
		if(dropped > 0) kept.push_back("... " + std::to_string(dropped) + " more failing lines");
		return kept;
	}

	std::string below(const Strings& lines) {
		if(lines.empty()) return "";
		return "\n" + text::join("\n", lines);
	}

	// The lines of an output without the blanks at its end, none of them longer than anybody reads.
	Strings readableLines(const std::string& output) {
		Strings lines = text::split("\n", text::trimRight(output));
		for(std::string& line : lines) {
			if(line.size() <= LONGEST_LINE) continue;
			line = std::string(encoding::wholeCharacters(line.substr(0, LONGEST_LINE))) + "...";
		}
		return lines;
	}

	std::string condensedPhp(const std::string& output) {
		const Strings lines = readableLines(output);
		Strings kept = failingLines(lines, PHP_FAILURE);
		const std::string& last = lines.back();
		if(!last.empty() && (kept.empty() || kept.back() != last)) kept.push_back(last);
		return below(kept);
	}

	// The last line of a run that passed. Of one that failed the lines that say so and the end of it, since every test
	// runner has a form of its own.
	std::string condensed(const std::string& output, bool hasPassed) {
		Strings lines = readableLines(output);
		if(lines == Strings{""}) return "";
		if(hasPassed) return below({lines.back()});
		const std::size_t ending = std::min(lines.size(), LAST_LINES);
		const Strings last(lines.end() - static_cast<std::ptrdiff_t>(ending), lines.end());
		lines.resize(lines.size() - ending);
		Strings kept = failingLines(lines, ANY_FAILURE);
		kept.insert(kept.end(), last.begin(), last.end());
		return below(kept);
	}

	bool isOneWord(const std::string& given) {
		return given.find_first_of(" \t\n") == std::string::npos;
	}

	std::string placed(const std::string& folder, const std::string& path) {
		if(text::startsWith(path, "/")) return path;
		return folder + "/" + path;
	}

	// Whether a shell that is started in the folder finds the program. A relative path begins there, and so does a
	// relative entry of PATH.
	bool isProgramIn(const std::string& folder, const std::string& name) {
		if(text::contains(name, "/")) return !process::find(placed(folder, name)).empty();
		const Strings entries = text::split(":", process::environmentValue("PATH"));
		return std::ranges::any_of(entries, [&](const std::string& entry) {
			return !process::find(placed(folder, entry) + "/" + name).empty();
		});
	}

	// The word of a command line that names its first program, after any NAME=value. '' when only the shell can tell,
	// as for a line that defines a function or sets PATH.
	std::string firstProgramOf(const std::string& line) {
		if(text::contains(line, "()")) return "";
		for(const std::string& word : shellWords::of(line).words) {
			if(word.find_first_of(SHELL_SYNTAX) != std::string::npos) return "";
			if(regex::matches("~^PATH\\+?=~", word)) return "";
			if(!regex::matches("~^[A-Za-z_][A-Za-z0-9_]*\\+?=~", word)) return word;
		}
		return "";
	}
}

projectCheck::projectCheck(const std::string& folder, const std::string& given, rights allowed)
	: folder(files::resolved(folder).value_or(folder)), given(given), allowed(allowed) {
	const std::string real = files::resolved(placed(this->folder, given)).value_or("");
	const bool isOwnFile = files::isFile(real) && files::isInside(real, this->folder);
	if(isOwnFile && text::endsWith(given, ".php")) {
		script = real;
	} else if(isOwnFile) {
		program = real;
		line = text::shellQuoted(real);
	} else if(!isPhp(given) && (!isOneWord(given) || isProgramIn(this->folder, given))) {
		line = given;
	}
}

bool projectCheck::isPhp(const std::string& given) {
	return text::endsWith(given, ".php") && isOneWord(given);
}

std::string projectCheck::obstacle() const {
	if(!script.empty() && process::find("php").empty()) return "php, which runs it, is not on PATH";
	if(!program.empty() && !files::isExecutable(program)) return given + " is not executable";
	if(allowed == rights::CONFINED) return confinedCheck::obstacle(folder);
	return "";
}

// The shell is asked, since it knows its own words, such as cd and if.
std::string projectCheck::missingProgram() const {
	const std::string name = firstProgramOf(line);
	if(name.empty()) return "";
	const process::result asked = process::run({
		.command = {"/bin/sh", "-c", "command -v -- \"$1\"", "sh", name},
		.folder = folder,
	});
	if(!asked.started || asked.exit == 0) return "";
	return name;
}

Strings projectCheck::command() const {
	Strings words = {"/bin/sh", "-c", line};
	if(!script.empty()) words = phpCommand();
	if(allowed == rights::CONFINED) return confinedCheck::command(folder, words);
	return words;
}

Strings projectCheck::phpCommand() const {
	Strings words = {"php"};
	// Not every system has it.
	if(!process::find("prlimit").empty()) words = {"prlimit", LARGEST_FILE, "php"};
	const Strings options = phpSandbox::options(folder, PHP_SECONDS - GRACE);
	words.insert(words.end(), options.begin(), options.end());
	words.push_back(script);
	return words;
}

Strings projectCheck::phpEnvironment() const {
	Strings variables = {"FT_CLI=1"};
	for(const std::string name : {"PATH", "HOME"}) variables.push_back(name + "=" + process::environmentValue(name));
	// Where the sandbox makes the check's own temporary folder.
	if(allowed == rights::CONFINED) variables.push_back("TMPDIR=" + files::temporaryFolder());
	return variables;
}

projectCheck::outcome projectCheck::run() const {
	// The shell would take an empty line for a success.
	if(!exists()) fail("cannot run " + given + ": it is not there");
	const bool isPhpFile = !script.empty();
	long long longest = MOST_SECONDS;
	std::optional<Strings> environment;
	if(isPhpFile) {
		longest = PHP_SECONDS;
		environment = phpEnvironment();
	}
	std::function<void(pid_t)> stop;
	pid_t stopped = 0;
	if(allowed == rights::CONFINED) {
		stop = [&](pid_t started) {
			stopped = started;
			confinedCheck::askToEnd(started);
		};
	}
	cappedText output;
	cappedText errors;
	const double started = wallClock::preciseNow();
	const process::result ran = process::run({
		.command = command(),
		.folder = folder,
		.environment = environment,
		.mergesErrors = !isPhpFile,
		.timeout = static_cast<double>(longest),
		.stop = stop,
		.leadsGroup = true,
		.takeOutput = [&](std::string_view bytes) { output.add(bytes); },
		.takeErrors = [&](std::string_view bytes) { errors.add(bytes); },
	});
	if(!ran.started) fail("cannot run " + given + ": " + files::lastProblem());
	if(stopped > 0) sandbox::removeFolderOf(stopped);
	const bool hasPassed = ran.exit == 0 && !ran.timedOut;
	std::string status = "exit " + std::to_string(ran.exit);
	if(ran.timedOut) status = "KILLED after " + std::to_string(longest) + " seconds";
	std::string text = given + ": " + status + text::format(" (%.2fs)", wallClock::preciseNow() - started);
	if(isPhpFile) {
		text += condensedPhp(output.text() + errors.text());
	} else {
		text += condensed(output.text(), hasPassed);
	}
	return {hasPassed, text};
}
