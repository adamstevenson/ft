#include "settingsFile.h"

#include "fail.h"
#include "files.h"
#include "jsonDocument.h"
#include "jsonErrorLocator.h"
#include "process.h"

#include <cerrno>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
	const std::string BELOW_CONFIG = "/ft/config.json";
	const std::string HOME_PREFIX = "~/";

	// '' when neither the environment nor the system names one.
	std::string homeFolder() {
		const std::string home = process::environmentValue("HOME");
		if(!home.empty()) return text::trimRight(home, "/");
		const struct passwd* account = ::getpwuid(::getuid());
		if(account == nullptr || account->pw_dir == nullptr) return "";
		return text::trimRight(account->pw_dir, "/");
	}

	Json parsed(const std::string& content) {
		const jsonDocument document = jsonDocument::parse(content);
		if(!document.problem().empty()) {
			settingsFile::refuse("it is not valid JSON: " + jsonErrorLocator::explained(content, document.problem()));
		}
		if(!document.root().isObject()) settingsFile::refuse("it has to be one JSON object, {...}");
		if(document.hadRepeatedKey()) {
			settingsFile::refuse("it gives a key twice in one object, and only one of the two would count");
		}
		return document.root().copy();
	}
}

std::string settingsFile::path() {
	const std::string named = process::environmentValue("FT_CONFIG");
	if(!named.empty()) return expanded(named);
	const std::string configFolder = process::environmentValue("XDG_CONFIG_HOME");
	if(text::startsWith(configFolder, "/")) return text::trimRight(configFolder, "/") + BELOW_CONFIG;
	return homeFolder() + "/.config" + BELOW_CONFIG;
}

bool settingsFile::isThere() {
	struct stat found;
	if(::lstat(path().c_str(), &found) == 0) return true;
	return errno != ENOENT && errno != ENOTDIR;
}

Json settingsFile::document() {
	if(!isThere()) return Json::object();
	const std::string file = path();
	if(files::exists(file) && !files::isFile(file)) refuse("it is not a regular file");
	const std::optional<std::string> content = files::read(file);
	if(!content) refuse("it cannot be read: " + files::lastProblem());
	return parsed(*content);
}

void settingsFile::refuse(const std::string& reason) {
	fail("the settings file " + path() + " cannot be used: " + reason);
}

std::string settingsFile::expanded(const std::string& path) {
	if(!text::startsWith(path, HOME_PREFIX)) return path;
	return homeFolder() + path.substr(1);
}
