#include "sandbox.h"

#include "callFilter.h"
#include "fail.h"
#include "files.h"
#include "fileWalls.h"
#include "process.h"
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

	// Those a search on PATH looks in, less any that would let in more than programs.
	Strings programFolders() {
		Strings folders;
		for(const std::string& named : text::split(":", process::environmentValue("PATH"))) {
			const std::string folder = files::resolved(named).value_or("");
			if(!text::startsWith(named, "/") || !files::isFolder(folder) || sandbox::holdsHome(folder)) continue;
			folders.push_back(folder);
			const std::string parent = files::folderOf(folder);
			if(files::nameOf(folder) != "bin" || sandbox::holdsHome(parent)) continue;
			for(const std::string& name : BESIDE_PROGRAMS) folders.push_back(parent + "/" + name);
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

	void allowWhatIsThere(const fileWalls& around) {
		for(const Strings& places : {SYSTEM_PLACES, programFolders()}) {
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

	bool isLetIn(const std::string& path, const Strings& places) {
		return std::any_of(places.begin(), places.end(), [&](const std::string& place) {
			return files::isAtOrInside(path, files::resolved(place).value_or(place));
		});
	}

	// A place that cannot be written moves below the temporary folder.
	void nameTemporaryFolder(const std::string& folder, const Strings& writable) {
		for(const char* const name : {"TMPDIR", "TMP", "TEMP"}) setVariable(name, folder);
		for(const keptPlace& place : KEPT_PLACES) {
			std::string used = process::environmentValue(place.variable);
			if(used.empty()) used = homeFolder() + "/" + place.usual;
			if(!isLetIn(used, writable)) used = folder + "/" + place.inside;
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
	const fileWalls around;
	allowWhatIsThere(around);
	for(const std::string& path : walls.readable) around.allowReading(path);
	for(const std::string& path : walls.writable) around.allowWriting(path);
	around.allowWriting(project);
	around.allowWriting(temporaryFolder);
	nameTemporaryFolder(temporaryFolder, walls.writable);
	around.raise();
	callFilter::raise(walls.hasNetwork);
}

Strings sandbox::variables() {
	return setVariables;
}
