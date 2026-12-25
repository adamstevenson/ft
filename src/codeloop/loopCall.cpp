#include "loopCall.h"

#include "encoding.h"
#include "fail.h"
#include "files.h"
#include "process.h"
#include "projectCheck.h"
#include "settingsFile.h"

#include <algorithm>
#include <cmath>

namespace {
	const Strings EFFORTS = {"low", "medium", "high", "xhigh", "max"};
	const Strings SWITCHES = {"--network", "--no-sandbox", "--dry-run"};
	const Strings VALUED = {"--folder", "--check", "--model", "--effort", "--budget", "--turns", "--read", "--write"};

	[[noreturn]] void refuse(const std::string& reason) {
		fail("codeloop: " + reason, FT_NO_MATCH);
	}

	bool isOption(const std::string& word) {
		return text::isOneOf(word, SWITCHES) || text::isOneOf(word, VALUED);
	}

	std::string pathGiven(const std::string& option, const std::string& given) {
		const std::string expanded = settingsFile::expanded(given);
		const std::optional<std::string> path = files::resolved(expanded);
		if(!path) refuse(option + " " + expanded + ": " + files::lastProblem());
		return *path;
	}

	std::string folderGiven(const std::string& option, const std::string& given) {
		const std::string path = pathGiven(option, given);
		if(!files::isFolder(path)) refuse(option + " " + path + " is no folder");
		return path;
	}

	double budgetGiven(const std::string& given) {
		const double budget = text::toReal(given);
		const bool isAmount = text::isNumeric(given) && budget > 0 && std::isfinite(budget);
		if(!isAmount) refuse("--budget takes dollars, such as 2 or 0.50");
		return budget;
	}

	long long turnsGiven(const std::string& given) {
		const long long turns = text::toInteger(given);
		if(!text::isDigits(given) || turns < 1) refuse("--turns takes a number from 1 up");
		return turns;
	}

	std::string effortGiven(const std::string& given) {
		if(!text::isOneOf(given, EFFORTS)) refuse("--effort is one of " + text::join(", ", EFFORTS));
		return given;
	}

	// Claude Code is told of them in JSON.
	void requireUtf8(const Strings& given) {
		for(const std::string& words : given) {
			if(encoding::isUtf8(words)) continue;
			refuse("\"" + encoding::scrubbed(words) + "\" is not UTF-8, so Claude Code cannot take it");
		}
	}
}

bool loopCall::isAsking(const Strings& arguments, const Strings& names) {
	const auto end = std::ranges::find(arguments, "--");
	return std::any_of(arguments.begin(), end, [&](const std::string& word) { return text::isOneOf(word, names); });
}

std::string loopCall::usage() {
	return "codeloop: gives Claude Code a coding task and holds it to the tests of the project.\n\n"
		"  codeloop [options] \"<task>\"      a task of - is read from stdin\n"
		"  codeloop [options] -- \"<task>\"   for a task that begins with -\n"
		"  codeloop --version, codeloop --help\n\n"
		"Claude Code runs without a window. Its only tools are those of ft-mcp, in a sandbox of the project. The\n"
		"tests run after each edit and at the end of each turn, and a turn that ends while they fail is followed by\n"
		"another.\n\n"
		"  --folder <folder>          the project; the current folder without it\n"
		"  --check <file or command>  the project's tests: a file in it, or a command line such as \"npm test\".\n"
		"                             Without it " + std::string(projectCheck::DEFAULT)
		+ ", in a project that has one\n"
		"  --model <id>               the model; without it the one Claude Code takes by itself\n"
		"  --effort <level>           " + text::join(", ", EFFORTS) + "; the default is low\n"
		"  --budget <dollars>         stops at this cost, as Claude Code counts it; the default is 2.00\n"
		"  --turns <number>           how often the model may be asked, the task included; the default is 4\n"
		"  --read <path>              also lets the sandbox read this; may be given again\n"
		"  --write <path>             also lets it write there; may be given again\n"
		"  --network                  lets it use the network\n"
		"  --no-sandbox               the tools and the tests run with all of your rights\n"
		"  --dry-run                  shows the command and the settings, and starts nothing\n"
		"  --help                     prints this\n\n"
		"The last line says what became of the task, what it cost and where the transcript is. The exit code is 0\n"
		"only when the model finished and the tests pass, or there are none. It is 2 for a call that is wrong, 128\n"
		"plus the signal after Ctrl-C and the like, and otherwise 1.\n";
}

loopCall loopCall::of(const Strings& arguments) {
	loopCall call;
	Strings words;
	call.take(arguments, words);
	if(words.empty()) refuse("there is no task. codeloop --help says how to give one");
	if(words.size() > 1) refuse("the task is one argument, so put it in quotes; more follows \"" + words[0] + "\"");
	call.task = words[0];
	if(call.task == "-") call.task = console::input();
	if(text::trim(call.task).empty()) refuse("the task is empty");
	call.settle();
	return call;
}

loopCall loopCall::ofHook(const Strings& arguments) {
	loopCall call;
	Strings words;
	call.take(arguments, words);
	if(!words.empty()) refuse("the hook takes options only");
	call.settle();
	return call;
}

// What stands after a -- is no option.
void loopCall::take(const Strings& arguments, Strings& words) {
	const std::size_t count = arguments.size();
	bool isAfterOptions = false;
	for(std::size_t index = 0; index < count; index++) {
		const std::string& argument = arguments[index];
		if(isAfterOptions || argument == "-" || !text::startsWith(argument, "-")) {
			words.push_back(argument);
			continue;
		}
		if(argument == "--") {
			isAfterOptions = true;
			continue;
		}
		if(takeSwitch(argument)) continue;
		const std::string name = argument.substr(0, argument.find('='));
		if(text::isOneOf(name, SWITCHES)) refuse(name + " takes no value");
		if(!text::isOneOf(name, VALUED)) {
			refuse("there is no option " + name + "; codeloop --help lists them, and a task that begins with - goes "
				"after --");
		}
		std::string value;
		if(name != argument) {
			value = argument.substr(name.size() + 1);
		} else if(index + 1 < count && !isOption(arguments[index + 1])) {
			value = arguments[++index];
		}
		if(text::trim(value).empty()) refuse(name + " needs a value");
		takeValue(name, value);
	}
}

bool loopCall::takeSwitch(const std::string& name) {
	if(name == "--network") {
		hasNetwork = true;
	} else if(name == "--no-sandbox") {
		isSandboxed = false;
	} else if(name == "--dry-run") {
		isDry = true;
	} else {
		return false;
	}
	return true;
}

void loopCall::takeValue(const std::string& name, const std::string& value) {
	if(name == "--folder") {
		folder = folderGiven(name, value);
	} else if(name == "--check") {
		check = text::trim(value);
		isCheckGiven = true;
	} else if(name == "--model") {
		model = value;
	} else if(name == "--effort") {
		effort = effortGiven(value);
	} else if(name == "--budget") {
		budget = budgetGiven(value);
	} else if(name == "--turns") {
		turns = turnsGiven(value);
	} else if(name == "--read") {
		readable.push_back(pathGiven(name, value));
	} else if(name == "--write") {
		writable.push_back(pathGiven(name, value));
	}
}

void loopCall::settle() {
	if(folder.empty()) folder = folderGiven("--folder", files::currentFolder());
	if(check.empty()) check = projectCheck::DEFAULT;
	requireUtf8({folder, check, model});
	requireUtf8(readable);
	requireUtf8(writable);
	const bool isOpened = hasNetwork || !readable.empty() || !writable.empty();
	if(!isOpened || isSandboxed) return;
	refuse("--read, --write and --network open the sandbox, and --no-sandbox leaves it out");
}

Strings loopCall::openings() const {
	Strings options;
	for(const std::string& path : readable) options.insert(options.end(), {"--read", path});
	for(const std::string& path : writable) options.insert(options.end(), {"--write", path});
	if(hasNetwork) options.push_back("--network");
	return options;
}
