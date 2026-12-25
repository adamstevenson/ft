#include "commitScope.h"

#include <algorithm>

namespace {
	// Their value is the next argument, which is no path.
	const Strings VALUE_OPTIONS = {"--message", "--file", "--template", "--reuse-message", "--reedit-message", "--author",
		"--date", "--cleanup", "--fixup", "--squash", "--trailer"};
	// They leave what is committed alone.
	const Strings PLAIN_OPTIONS = {"--amend", "--allow-empty", "--allow-empty-message", "--no-verify", "--verify",
		"--signoff", "--no-signoff", "--edit", "--no-edit", "--quiet", "--verbose", "--dry-run", "--short", "--branch",
		"--porcelain", "--long", "--null", "--status", "--no-status", "--reset-author", "--no-post-rewrite", "--only",
		"--gpg-sign", "--no-gpg-sign", "--untracked-files"};
	const Strings DISK_OPTIONS = {"--all", "--include"};
	const std::string KNOWN_LETTERS = "aiosneqvzuSmFcCt";
	// Letters whose value is the rest of the group, or else the next argument; and those whose value can only be attached.
	const std::string VALUE_LETTERS = "mFcCt";
	const std::string ATTACHED_VALUE_LETTERS = "uS";

	bool isLong(const std::string& option) {
		return text::startsWith(option, "--");
	}

	bool holds(const std::string& letters, char letter) {
		return letters.find(letter) != text::npos;
	}

	// The letters of a group such as -am. One that takes a value ends them: -mfix is -m with "fix".
	std::string lettersOf(const std::string& option) {
		std::string letters;
		for(const char letter : option.substr(1)) {
			letters += letter;
			if(holds(VALUE_LETTERS + ATTACHED_VALUE_LETTERS, letter)) break;
		}
		return letters;
	}

	bool isKnown(const std::string& option) {
		if(!isLong(option)) return lettersOf(option).find_first_not_of(KNOWN_LETTERS) == text::npos;
		const std::string name = option.substr(0, option.find('='));
		return text::isOneOf(name, VALUE_OPTIONS) || text::isOneOf(name, PLAIN_OPTIONS) || text::isOneOf(name, DISK_OPTIONS);
	}

	// -am, and not -mfix.
	bool takesNext(const std::string& option) {
		if(isLong(option)) return text::isOneOf(option, VALUE_OPTIONS);
		const std::string letters = lettersOf(option);
		return !letters.empty() && letters.size() + 1 == option.size() && holds(VALUE_LETTERS, letters.back());
	}

	bool takesFromDisk(const std::string& option) {
		if(isLong(option)) return text::isOneOf(option.substr(0, option.find('=')), DISK_OPTIONS);
		const std::string letters = lettersOf(option);
		return holds(letters, 'a') || holds(letters, 'i');
	}

	struct commitLine {
		Strings options;
		Strings paths;
	};

	commitLine lineOf(const Strings& arguments) {
		commitLine line;
		const std::size_t count = arguments.size();
		bool onlyPaths = false;
		for(std::size_t index = 1; index < count; index++) {
			const std::string& argument = arguments[index];
			if(argument.empty()) continue;
			if(onlyPaths || argument[0] != '-') {
				line.paths.push_back(argument);
			} else if(argument == "--") {
				onlyPaths = true;
			} else {
				line.options.push_back(argument);
				if(takesNext(argument)) index++;
			}
		}
		return line;
	}
}

commitScope commitScope::of(const Strings& arguments) {
	const commitLine line = lineOf(arguments);
	if(!std::ranges::all_of(line.options, isKnown) || std::ranges::any_of(line.options, takesFromDisk)) return {};
	if(line.paths.empty()) return {.isStagedOnly = true};
	return {.paths = line.paths};
}
