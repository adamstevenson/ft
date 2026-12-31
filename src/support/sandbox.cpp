#include "sandbox.h"

#include "callFilter.h"
#include "fail.h"
#include "files.h"
#include "fileWalls.h"
#include "process.h"
#include "regex.h"
#include "settingsFile.h"

#include <algorithm>
#include <cstdlib>
#include <unistd.h>
#include <vector>

namespace {
	// resolv.conf is on many systems a link to a file below /run.
	const Strings SYSTEM_PLACES = {"/usr", "/bin", "/sbin", "/lib", "/lib32", "/lib64", "/libx32", "/etc",
		"/etc/resolv.conf", "/opt", "/nix/store", "/gnu/store", "/snap", "/proc", "/sys/devices/system",
		"/sys/fs/cgroup"};
	const Strings DEVICES = {"/dev/null", "/dev/zero", "/dev/full", "/dev/random", "/dev/urandom"};
	// Beside a folder of programs that is named bin: what those programs load.
	const Strings BESIDE_PROGRAMS = {"lib", "lib64", "libexec", "include"};
	// Without them git commits under no name, or refuses to run. ~/.config/git/credentials is not among them.
	const Strings GIT_SETTINGS = {".gitconfig", ".config/git/config", ".config/git/ignore", ".config/git/attributes"};

	// What the settings of git are made of: the header of a section with its name and the part in quotes, a comment, or a
	// variable with its name, what stands before the value, and the value as written.
	const std::string GIT_SETTING = R"x(~\[([A-Za-z0-9.-]++)(?:[ \t]++"((?:[^"\\\n]|\\.)*+)")?\]|[#;][^\n]*+)x"
		R"x(|([A-Za-z][A-Za-z0-9-]*+)([ \t]*+=[ \t]*+)((?:"(?:[^"\\]|\\[\s\S])*+"|\\(?:\r\n|[\s\S])|[^"\\\n#;])*+)~)x";
	// A condition on where the repository is, seen from the folder of the settings.
	const std::string CONDITION_FROM_HERE = R"(~^(\[[^ \t]+[ \t]+"gitdir(?:/i)?:)\.(?=/)~)";
	const std::string BYTE_ORDER_MARK = "\xEF\xBB\xBF";

	// Where programs keep what is theirs: the variable that names the place, the place below the home folder without
	// it, and the one below the temporary folder.
	struct keptPlace {
		std::string variable;
		std::string usual;
		std::string inside;
	};

	const std::vector<keptPlace> KEPT_PLACES = {{"XDG_CACHE_HOME", ".cache", "cache"},
		{"XDG_STATE_HOME", ".local/state", "state"}, {"npm_config_cache", ".npm", "cache/npm"}};

	Strings setVariables;

	std::string homeFolder() {
		return files::resolved(settingsFile::expanded("~/")).value_or("");
	}

	std::string projectOf(const sandbox::walls& walls) {
		const std::optional<std::string> folder = files::resolved(walls.folder);
		if(!folder || !files::isFolder(*folder)) fail("the sandbox has no folder " + walls.folder);
		if(!sandbox::holdsHome(*folder)) return *folder;
		fail("the sandbox is for one project, and " + *folder + " holds your home folder; name a folder below it");
	}

	// The path without symlinks, as far as it is there.
	std::string resolvedWhereThere(const std::string& path) {
		std::string there = path;
		while(!files::exists(there) && files::folderOf(there) != there) there = files::folderOf(there);
		const std::string real = files::resolved(there).value_or(there);
		const std::string missing = files::below(there, path);
		if(missing.empty()) return real;
		return real + "/" + missing;
	}

	bool isLetIn(const std::string& path, const Strings& places) {
		const std::string real = resolvedWhereThere(path);
		return std::any_of(places.begin(), places.end(), [&](const std::string& place) {
			return files::isAtOrInside(real, files::resolved(place).value_or(place));
		});
	}

	// Whether the way to the path, link by link, goes through one of the places. What can write there can then lead it
	// anywhere. So it is for a path that is not there.
	bool goesThrough(const std::string& path, const Strings& places) {
		std::string reached = "/";
		if(!text::startsWith(path, "/")) reached = files::currentFolder();
		for(const std::string& name : text::split("/", path)) {
			if(name.empty()) continue;
			const std::string next = reached + "/" + name;
			const std::optional<std::string> real = files::resolved(next);
			if(!real || isLetIn(*real, places)) return true;
			if(const std::optional<std::string> target = files::linkTarget(next)) {
				std::string whole = *target;
				if(!text::startsWith(whole, "/")) whole = reached + "/" + whole;
				if(goesThrough(whole, places)) return true;
			}
			reached = *real;
		}
		return false;
	}

	// Those a search on PATH looks in, less any that would let in more than programs, and any that a program in this
	// sandbox could lead elsewhere for the next one.
	Strings programFolders(const Strings& changeable) {
		Strings folders;
		for(const std::string& named : text::split(":", process::environmentValue("PATH"))) {
			const std::string folder = files::resolved(named).value_or("");
			if(!text::startsWith(named, "/") || !files::isFolder(folder) || sandbox::holdsHome(folder)) continue;
			if(goesThrough(named, changeable)) continue;
			folders.push_back(folder);
			const std::string parent = files::folderOf(folder);
			if(files::nameOf(folder) != "bin" || sandbox::holdsHome(parent)) continue;
			for(const std::string& name : BESIDE_PROGRAMS) {
				const std::string beside = files::resolved(parent + "/" + name).value_or("");
				if(files::folderOf(beside) != parent || sandbox::holdsHome(beside)) continue;
				if(!goesThrough(parent + "/" + name, changeable)) folders.push_back(beside);
			}
		}
		return folders;
	}

	Strings settingsFiles() {
		Strings paths = {settingsFile::path()};
		const std::string home = homeFolder();
		if(home.empty()) return paths;
		for(const std::string& name : GIT_SETTINGS) paths.push_back(home + "/" + name);
		return paths;
	}

	void allowWhatIsThere(const fileWalls& around, const Strings& changeable) {
		for(const Strings& places : {SYSTEM_PLACES, programFolders(changeable)}) {
			for(const std::string& place : places) {
				if(files::exists(place)) around.allowReading(place);
			}
		}
		for(const std::string& file : settingsFiles()) {
			if(files::isFile(file)) around.allowReading(file);
		}
		for(const std::string& device : DEVICES) {
			if(files::exists(device)) around.allowDevice(device);
		}
	}

	void setVariable(const std::string& name, const std::string& value) {
		if(::setenv(name.c_str(), value.c_str(), 1) != 0) fail("the sandbox cannot set " + name);
		setVariables.push_back(name + "=" + value);
	}

	// What a backslash and this byte stand for in git's settings.
	std::string escapedText(char byte) {
		if(byte == 'n') return "\n";
		if(byte == 't') return "\t";
		if(byte == 'b') return "\b";
		// The value goes on in the next line.
		if(byte == '\n') return "";
		return std::string(1, byte);
	}

	// The value of a variable in git's settings as git takes it: without the quotes, the escapes, and the blanks at its
	// end that no quotes hold.
	std::string plainValue(const std::string& given) {
		const std::string written = text::replace("\r\n", "\n", given);
		std::string value;
		std::size_t length = 0;
		bool isQuoted = false;
		for(std::size_t at = 0; at < written.size(); at++) {
			const char byte = written[at];
			if(byte == '"') {
				isQuoted = !isQuoted;
			} else if(byte == '\\' && at + 1 < written.size()) {
				at++;
				value += escapedText(written[at]);
			} else {
				value += byte;
				if(!isQuoted && text::contains(text::whitespace, std::string_view(&byte, 1))) continue;
			}
			length = value.size();
		}
		return value.substr(0, length);
	}

	std::string quotedValue(const std::string& value) {
		std::string quoted = "\"";
		for(const char byte : value) {
			if(byte == '\n') {
				quoted += "\\n";
				continue;
			}
			if(byte == '"' || byte == '\\') quoted += '\\';
			quoted += byte;
		}
		return quoted + "\"";
	}

	// The folder as the start of a pattern in the quotes of a header.
	std::string asPattern(const std::string& folder) {
		std::string pattern;
		for(const char byte : folder) {
			if(byte == '*' || byte == '?' || byte == '[' || byte == '\\') pattern += "\\\\";
			if(byte == '"' || byte == '\\') pattern += '\\';
			pattern += byte;
		}
		return pattern;
	}

	// Git looks for an include from the folder of the file that names it, and a copy is in another one.
	std::string withAbsoluteIncludes(const std::string& settings, const std::string& file) {
		const std::string folder = files::folderOf(file);
		// Git follows links for a condition, and not for a path.
		const std::string realFolder = files::folderOf(files::resolved(file).value_or(file));
		bool isInclude = false;
		const std::string changed = regex::replaceEach(GIT_SETTING, [&](const regex::match& found) {
			if(found.has(1)) {
				const std::string section = text::lower(found[1]);
				const bool isConditional = section == "includeif" && found.has(2);
				isInclude = isConditional || (section == "include" && !found.has(2));
				if(!isConditional) return found[0];
				const std::optional<regex::match> condition = regex::first(CONDITION_FROM_HERE, found[0]);
				if(!condition) return found[0];
				return (*condition)[1] + asPattern(realFolder) + found[0].substr(condition->end());
			}
			if(!isInclude || text::lower(found[3]) != "path") return found[0];
			const std::string path = plainValue(found[5]);
			for(const char* const start : {"/", "~", "%(prefix)/"}) {
				if(text::startsWith(path, start)) return found[0];
			}
			return found[3] + found[4] + quotedValue(folder + "/" + path);
		}, settings);
		if(regex::lastFailed()) fail("the sandbox cannot read the git settings " + file);
		return changed;
	}

	// The files git takes the user's settings from, the one that counts most last.
	Strings gitSettingsFiles() {
		const std::string named = process::environmentValue("GIT_CONFIG_GLOBAL");
		if(text::startsWith(named, "/")) return {named};
		if(!named.empty()) return {files::currentFolder() + "/" + named};
		const std::string home = homeFolder();
		const std::string configFolder = process::environmentValue("XDG_CONFIG_HOME");
		Strings paths;
		if(text::startsWith(configFolder, "/")) {
			paths.push_back(text::trimRight(configFolder, "/") + "/git/config");
		} else if(!home.empty()) {
			paths.push_back(home + "/.config/git/config");
		}
		if(!home.empty()) paths.push_back(home + "/.gitconfig");
		return paths;
	}

	// A rule lets in the file that is there now, and git does not start when another has taken its place. So it reads a
	// copy of the user's settings, also when there are none yet.
	void copyGitSettings(const std::string& folder, const Strings& changeable) {
		const Strings usual = settingsFiles();
		std::string copied;
		for(const std::string& file : gitSettingsFiles()) {
			if(!files::isFile(file)) continue;
			// A link that a program in a sandbox may have made is not to bring in a file from outside.
			const bool isOwn = text::isOneOf(file, usual) || !goesThrough(file, changeable);
			if(!isOwn && !isLetIn(file, changeable)) continue;
			std::optional<std::string> settings = files::read(file);
			// Git too goes on without one that the user may not read.
			if(!settings) continue;
			if(text::startsWith(*settings, BYTE_ORDER_MARK)) settings->erase(0, BYTE_ORDER_MARK.size());
			copied += withAbsoluteIncludes(*settings, file) + "\n";
		}
		const std::string copy = folder + "/gitconfig";
		if(!files::write(copy, copied)) fail("the sandbox cannot write " + copy + ": " + files::lastProblem());
		setVariable("GIT_CONFIG_GLOBAL", copy);
	}

	// A place that cannot be written moves below the temporary folder.
	void nameTemporaryFolder(const std::string& folder, const Strings& writable) {
		for(const char* const name : {"TMPDIR", "TMP", "TEMP"}) setVariable(name, folder);
		for(const keptPlace& place : KEPT_PLACES) {
			std::string used = process::environmentValue(place.variable);
			if(used.empty()) used = homeFolder() + "/" + place.usual;
			if(!text::startsWith(used, "/") || !isLetIn(used, writable)) used = folder + "/" + place.inside;
			setVariable(place.variable, used);
		}
		// ft tmp takes its files below it when it is set, and it is outside.
		::unsetenv("CLAUDE_JOB_DIR");
	}

	void refuseThreads() {
		const std::optional<Strings> threads = files::names("/proc/self/task");
		if(!threads) fail("the sandbox cannot count the threads of this process: " + files::lastProblem());
		if(threads->size() != 1) fail("the sandbox has to be made before this process starts a second thread");
	}

	// What was opened before is not held back, and a socket or a file of the program outside may be among it.
	void closeOpened() {
		const std::optional<Strings> descriptors = files::names("/proc/self/fd");
		if(!descriptors) fail("the sandbox cannot see what files are open: " + files::lastProblem());
		for(const std::string& descriptor : *descriptors) {
			const long long number = text::toInteger(descriptor);
			if(number > STDERR_FILENO) ::close(static_cast<int>(number));
		}
	}
}

std::string sandbox::missing() {
	const std::string lacking = fileWalls::missing();
	if(!lacking.empty()) return lacking;
	return callFilter::missing();
}

Strings sandbox::gaps() {
	if(fileWalls::holdSignals()) return {};
	return {"This kernel cannot keep signals inside, so a program in the sandbox can end your other programs; "
		"Linux 6.12 and newer can."};
}

bool sandbox::holdsHome(const std::string& folder) {
	const std::string home = homeFolder();
	return folder == "/" || (!home.empty() && files::isAtOrInside(home, folder));
}

void sandbox::confine(const walls& walls, const std::string& temporaryFolder) {
	const std::string lacking = missing();
	if(!lacking.empty()) fail(lacking);
	const std::string project = projectOf(walls);
	refuseThreads();
	if(::chdir(project.c_str()) != 0) {
		files::setSystemProblem();
		fail("the sandbox cannot use " + project + ": " + files::lastProblem());
	}
	closeOpened();
	Strings changeable = walls.writable;
	changeable.push_back(project);
	const fileWalls around;
	allowWhatIsThere(around, changeable);
	for(const std::string& path : walls.readable) around.allowReading(path);
	for(const std::string& path : walls.writable) around.allowWriting(path);
	around.allowWriting(project);
	around.allowWriting(temporaryFolder);
	nameTemporaryFolder(temporaryFolder, changeable);
	copyGitSettings(temporaryFolder, changeable);
	around.raise();
	callFilter::raise(walls.hasNetwork);
}

Strings sandbox::variables() {
	return setVariables;
}
