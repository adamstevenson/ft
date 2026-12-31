#include "claudeSettings.h"

#include "fail.h"
#include "files.h"
#include "jsonDocument.h"
#include "jsonErrorLocator.h"
#include "regex.h"
#include "temporaryFile.h"
#include "wallClock.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#include <utility>

namespace {
	Json without(const Json& list, const Json& left) {
		Json kept = Json::list();
		for(const Json& item : list.items()) {
			if(!(item == left)) kept.push(item);
		}
		return kept;
	}

	void dropEmpty(Json& fields, const std::string& key) {
		if(fields.has(key) && fields[key].size() == 0) fields.fields().erase(key);
	}

	// The right to replace a file in a folder, which one of these programs at a time has. The lock is on the folder, so
	// no file is left of it. Where there can be no lock, or another program keeps it, the work goes on without: what
	// was changed meanwhile is found before the file is replaced.
	class folderLock {
	public:
		explicit folderLock(const std::string& folder)
			: descriptor(::open(folder.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC)) {
			if(descriptor < 0) return;
			const double end = wallClock::preciseNow() + LONGEST_WAIT;
			while(::flock(descriptor, LOCK_EX | LOCK_NB) != 0 && wallClock::preciseNow() < end) {
				if(errno != EWOULDBLOCK && errno != EINTR) return;
				wallClock::sleep(BETWEEN_TRIES);
			}
		}

		~folderLock() {
			if(descriptor >= 0) ::close(descriptor);
		}

		folderLock(const folderLock&) = delete;
		folderLock& operator=(const folderLock&) = delete;

	private:
		static constexpr double LONGEST_WAIT = 2;
		static constexpr double BETWEEN_TRIES = 0.01;
		int descriptor;
	};

	mode_t modeOfNewFile() {
		// Reading the umask takes setting it.
		const mode_t kept = ::umask(0);
		::umask(kept);
		return 0666 & ~kept;
	}

	// Where a write to the path would go: past the links, also when the last one leads to no file yet.
	std::string followed(const std::string& path) {
		constexpr int MOST_LINKS = 40;
		if(const std::optional<std::string> there = files::resolved(path)) return *there;
		std::string place = path;
		for(int links = 0; links < MOST_LINKS; links++) {
			const std::optional<std::string> target = files::linkTarget(place);
			if(!target) return place;
			if(text::startsWith(*target, "/")) {
				place = *target;
			} else {
				place = files::folderOf(place) + "/" + *target;
			}
		}
		files::setProblem(std::strerror(ELOOP));
		return "";
	}
}

claudeSettings::claudeSettings(const std::string& path, const std::string& program)
	: path(path), program(program), bytesRead(content()), settings(Json::object()) {
	if(bytesRead) {
		settings = parsed(*bytesRead);
		requireShape("hooks", std::as_const(settings)["hooks"].fields().keys());
		requireShape("permissions", {"allow", "deny"});
	}
	before = text();
}

std::optional<std::string> claudeSettings::content() const {
	if(!files::exists(path)) return std::nullopt;
	std::optional<std::string> bytes = files::read(path);
	if(!bytes) fail(program + ": cannot read " + path + ": " + files::lastProblem());
	return bytes;
}

Json claudeSettings::parsed(const std::string& bytes) const {
	const jsonDocument document = jsonDocument::parse(bytes);
	std::string reason;
	if(!document.problem().empty()) {
		reason = jsonErrorLocator::explained(bytes, document.problem());
	} else if(!document.root().isObject()) {
		reason = "it has to be one object, {...}";
	} else if(document.hadRepeatedKey()) {
		reason = "it gives a key twice in one object, and only one of the two would stay";
	}
	if(reason.empty()) return document.root().copy();
	fail(program + ": " + path + " is not valid JSON for settings, so it stays as it is: " + reason);
}

void claudeSettings::requireShape(const std::string& key, const Strings& lists) const {
	const Json& held = settings[key];
	if(!held.isNull() && !held.isObject()) {
		fail(program + ": " + path + ": " + key + " is no object, so it stays as it is");
	}
	for(const std::string& name : lists) {
		if(held[name].isNull() || held[name].isList()) continue;
		fail(program + ": " + path + ": " + key + "." + name + " is no list, so it stays as it is");
	}
}

Json claudeSettings::entryOf(const hookPlace& place, const std::string& command) {
	Json hook = Json::object({{"type", "command"}, {"command", command}});
	if(place.seconds > 0) hook["timeout"] = place.seconds;
	if(!place.message.empty()) hook["statusMessage"] = place.message;
	Json entry = Json::object();
	if(!place.matcher.empty()) entry["matcher"] = place.matcher;
	entry["hooks"] = Json::list({hook});
	return entry;
}

void claudeSettings::putHook(const hookPlace& place, const std::string& command, const Strings& known) {
	if(plainCommand(place.event, known).empty() && !sharedCommand(place.event, known).empty()) return;
	const Json entry = entryOf(place, command);
	Json& entries = settings["hooks"][place.event];
	const Json others = withoutHook(entries, known);
	const bool isThereAlone = without(entries, entry) == others && others.size() + 1 == entries.size();
	if(isThereAlone) return;
	entries = others;
	entries.push(entry);
}

void claudeSettings::takeHook(const std::string& event, const Strings& known) {
	if(hookCommand(event, known).empty()) return;
	Json& hooks = settings["hooks"];
	hooks[event] = withoutHook(hooks[event], known);
	dropEmpty(hooks, event);
	dropEmpty(settings, "hooks");
}

std::string claudeSettings::hookCommand(const std::string& event, const Strings& known) const {
	return firstCommand(event, known, [](const hookUse&) { return true; });
}

std::string claudeSettings::plainCommand(const std::string& event, const Strings& known) const {
	return firstCommand(event, known, [](const hookUse& use) { return !use.doesMore; });
}

std::string claudeSettings::sharedCommand(const std::string& event, const Strings& known) const {
	return firstCommand(event, known, [](const hookUse& use) { return use.doesMore; });
}

// Of those that run such a hook.
std::string claudeSettings::firstCommand(const std::string& event, const Strings& known,
	const std::function<bool(const hookUse&)>& isMeant) const {
	for(const Json& entry : settings["hooks"][event].items()) {
		for(const Json& hook : entry["hooks"].items()) {
			const hookUse use = useOf(hook, known);
			if(use.runsOne && isMeant(use)) return hook["command"].text();
		}
	}
	return "";
}

// A command that runs the hook of another program too does more than run this one.
hookUse claudeSettings::useOf(const Json& hook, const Strings& known) const {
	hookUse use = hookUse::of(hook["command"].text(), known);
	if(heeded.empty() || !use.runsOne) return use;
	const auto isHeeded = [&](const std::string& called) { return calledProgram::isOf(called, heeded); };
	use.runsOne = std::ranges::any_of(use.programs, isHeeded);
	if(!std::ranges::all_of(use.programs, isHeeded)) use.doesMore = true;
	return use;
}

Json claudeSettings::othersIn(const Json& hooks, const Strings& known) const {
	Json others = Json::list();
	for(const Json& hook : hooks.items()) {
		const hookUse use = useOf(hook, known);
		if(!use.runsOne || use.doesMore) others.push(hook);
	}
	return others;
}

// An entry can hold hooks of the owner's beside these, and those stay.
Json claudeSettings::withoutHook(const Json& entries, const Strings& known) const {
	Json kept = Json::list();
	for(const Json& entry : entries.items()) {
		const Json others = othersIn(entry["hooks"], known);
		if(!entry["hooks"].isList() || others.size() == entry["hooks"].size()) {
			kept.push(entry);
		} else if(others.size() > 0) {
			Json rest = entry;
			rest["hooks"] = others;
			kept.push(rest);
		}
	}
	return kept;
}

Strings claudeSettings::permissions(const std::string& kind) const {
	return settings["permissions"][kind].texts();
}

Strings claudeSettings::addPermissions(const std::string& kind, const Strings& entries) {
	const Strings present = permissions(kind);
	Strings added;
	for(const std::string& entry : entries) {
		if(text::isOneOf(entry, present) || text::isOneOf(entry, added)) continue;
		settings["permissions"][kind].push(entry);
		added.push_back(entry);
	}
	return added;
}

void claudeSettings::takePermissions(const std::string& kind, const Strings& entries) {
	const Strings present = permissions(kind);
	if(std::ranges::none_of(entries, [&](const std::string& entry) { return text::isOneOf(entry, present); })) return;
	Json& permissions = settings["permissions"];
	for(const std::string& entry : entries) permissions[kind] = without(permissions[kind], entry);
	dropEmpty(permissions, kind);
	dropEmpty(settings, "permissions");
}

std::string claudeSettings::agent() const {
	return settings["agent"].text();
}

void claudeSettings::setAgent(const std::string& name) {
	if(name.empty()) {
		settings.fields().erase("agent");
	} else {
		settings["agent"] = name;
	}
}

bool claudeSettings::hasChanged() const {
	return text() != before;
}

// JSON has no line break inside a text, so the blanks a line begins with are its indentation, four a level.
std::string claudeSettings::text() const {
	const std::string pretty = settings.encoded({.pretty = true, .bareSlashes = true, .bareUnicode = true,
		.keepsZeroFraction = true}).value_or("");
	if(pretty.empty()) fail(program + ": " + path + " holds text that is not UTF-8");
	return regex::replaceEach("~^ +~m", [](const regex::match& indent) { return std::string(indent.length() / 2, ' '); },
		pretty) + "\n";
}

// The new file takes the place of the old one in one step, so a session that starts meanwhile reads one of the two.
std::string claudeSettings::save() const {
	const std::string folder = files::folderOf(path);
	const bool isThere = files::isFolder(folder) || files::makeFolder(folder, 0777, true) || files::isFolder(folder);
	if(!isThere) failToWrite(folder);
	const std::string target = followed(path);
	if(target.empty()) failToWrite(path);
	const folderLock untilReplaced(files::folderOf(target));
	temporaryFile written("." + files::nameOf(target) + ".", files::folderOf(target));
	if(!isFilled(written.path(), target)) failToWrite(target);
	if(content() != bytesRead) {
		fail(program + ": " + path + " was changed by another program meanwhile, so it stays as it is; run this again");
	}
	std::string backup;
	if(bytesRead) backup = copyOf(path, program);
	if(!files::rename(written.path(), target)) failToWrite(target);
	written.forget();
	return backup;
}

std::string claudeSettings::copyOf(const std::string& path, const std::string& program) {
	const std::string named = path + ".bak-" + program + "-" + wallClock::format("Ymd-His", wallClock::now());
	std::string copy = named;
	for(int number = 2; files::linkStatus(copy); number++) copy = named + "-" + std::to_string(number);
	if(!files::copyToNew(path, copy)) fail(program + ": cannot write " + copy + ": " + files::lastProblem());
	return copy;
}

bool claudeSettings::isFilled(const std::string& file, const std::string& target) const {
	if(file.empty() || !files::write(file, text())) return false;
	const std::optional<struct stat> old = files::status(target);
	if(!old) return files::setMode(file, modeOfNewFile());
	if(!files::setMode(file, old->st_mode & 0777)) return false;
	// Only root can give it back to another owner.
	if(old->st_uid == ::geteuid() || ::chown(file.c_str(), old->st_uid, old->st_gid) == 0) return true;
	files::setSystemProblem();
	return false;
}

void claudeSettings::failToWrite(const std::string& file) const {
	fail(program + ": cannot write " + file + ": " + files::lastProblem());
}
