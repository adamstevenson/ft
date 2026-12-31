#include "serverSandbox.h"

#include "fail.h"
#include "files.h"
#include "settingsFile.h"
#include "wording.h"

namespace {
	const std::string USAGE = "ft-mcp takes no arguments, or --sandbox [<folder>] [--read <path>]... "
		"[--write <path>]... [--network]";
	const std::string OPTION_START = "--";
	const Strings NETWORK_TOOLS = {"http", "dns", "tls", "reach"};
	// The relay of ft_rs is a program of the user's with keys in the home folder.
	const std::string RELAY = "rs";

	// The words of a command line, taken from the first on.
	class givenWords {
	public:
		explicit givenWords(const Strings& words) : words(words) {}

		bool isAtEnd() const { return next == words.size(); }
		bool isAtOption() const { return !isAtEnd() && text::startsWith(words[next], OPTION_START); }
		const std::string& take() { return words[next++]; }

		// The absolute path of what is there; a client that uses no shell gives ~/ as it stands.
		std::string takePath(const std::string& option) {
			if(isAtEnd() || isAtOption()) fail(option + " needs a path after it. " + USAGE);
			const std::string given = settingsFile::expanded(take());
			// As from a variable of a script that is not set; taken for the current folder it would open that.
			if(given.empty()) fail(option + " has an empty path after it. " + USAGE);
			const std::optional<std::string> path = files::resolved(given);
			if(!path) fail(option + " " + given + ": " + files::lastProblem());
			return *path;
		}

	private:
		const Strings& words;
		std::size_t next = 0;
	};
}

serverSandbox serverSandbox::of(const Strings& arguments) {
	serverSandbox given;
	given.asWalls.folder = files::currentFolder();
	givenWords words(arguments);
	while(!words.isAtEnd()) {
		const std::string option = words.take();
		if(option == "--sandbox") {
			if(given.asked) fail(option + " is given twice; --write adds a folder");
			given.asked = true;
			if(!words.isAtEnd() && !words.isAtOption()) given.asWalls.folder = words.takePath(option);
		} else if(option == "--read") {
			given.asWalls.readable.push_back(words.takePath(option));
		} else if(option == "--write") {
			given.asWalls.writable.push_back(words.takePath(option));
		} else if(option == "--network") {
			given.asWalls.hasNetwork = true;
		} else {
			fail("there is no option '" + option + "'. " + USAGE);
		}
	}
	if(!given.asked && !arguments.empty()) fail(arguments[0] + " goes with --sandbox. " + USAGE);
	return given;
}

Strings serverSandbox::uselessTools() const {
	if(!asked) return {};
	Strings useless = {RELAY};
	if(!asWalls.hasNetwork) useless.insert(useless.end(), NETWORK_TOOLS.begin(), NETWORK_TOOLS.end());
	return useless;
}

std::string serverSandbox::instructions() const {
	if(!asked) return "";
	Strings writable = asWalls.writable;
	// By its path, as no tool puts the value of a variable in its place.
	writable.insert(writable.begin(), {asWalls.folder, files::temporaryFolder() + " ($TMPDIR)"});
	std::string words = "You are in a sandbox: only " + briefList::of(writable) + " can be written; ";
	// Short, as with the paths and the other instructions it has to stay below servedInstructions::MOST_CHARACTERS.
	const std::string others = "else only system folders and those on PATH";
	if(asWalls.readable.empty()) {
		words += others + " can be read";
	} else {
		words += briefList::of(asWalls.readable) + " can be read, " + others;
	}
	if(!asWalls.hasNetwork) words += "; no network and no ft_" + text::join(", ft_", NETWORK_TOOLS);
	return words + "; programs end with the session. ";
}
