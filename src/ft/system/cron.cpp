#include "argParser.h"
#include "commands.h"
#include "cronFile.h"
#include "fail.h"
#include "files.h"
#include "ftReport.h"
#include "hiddenPath.h"
#include "procTable.h"
#include "process.h"
#include "regex.h"
#include "shownPath.h"
#include "timeReading.h"
#include "wallClock.h"
#include "wording.h"
#include "zoneLookup.h"

#include <set>
#include <unistd.h>

namespace {
	constexpr std::size_t COMMAND_CLIP = 160;
	const std::string USAGE = "usage: ft cron [--from <time>] [<crontab file> | --stdin]";
	const std::string STDIN = "stdin";
	const std::string ISO_UTC = "Y-m-d\\TH:i:s\\Z";
	// Files in /etc/cron.d that no cron is meant to run: hidden ones, an editor's copies and what a package left there.
	const std::string LEFTOVER_NAME = "/^[.#]|(?:~|\\.rpm(?:save|orig|new)|\\.dpkg-\\w+)$/";
	// Debian's cron skips every other name there too.
	const std::string DEBIAN_NAME = "~^[A-Za-z0-9_-]+$~";
	const Strings SCRIPT_FOLDERS = {"etc/cron.hourly", "etc/cron.daily", "etc/cron.weekly", "etc/cron.monthly"};

	// Where cron keeps its tables, found from the files themselves, so that no crontab program is needed.
	class cronSources {
	public:
		// Path to owner, '' for a system file.
		orderedMap<std::string, std::string> ownersByCrontab;
		Strings unreadable;
		Strings absent;
		// "cron.daily: a, b"
		Strings scripts;
		// Files of ownersByCrontab whose names only some crons take.
		Strings skippedByDebian;

		explicit cronSources(const std::string& root) {
			addFile(root + "etc/crontab", "");
			addSystemFolder(root + "etc/cron.d");
			addSpool(userCrontabs(root + "var/spool/cron"));
			for(const std::string& folder : SCRIPT_FOLDERS) addScripts(root + folder);
		}

	private:
		// Users' crontabs are in crontabs on Debian, in tabs on openSUSE, and in the spool itself on Red Hat.
		static std::string userCrontabs(const std::string& spool) {
			for(const std::string name : {"/crontabs", "/tabs"}) {
				if(files::isFolder(spool + name)) return spool + name;
			}
			return spool;
		}

		void addScripts(const std::string& folder) {
			if(!files::exists(folder)) return;
			Strings names = namesIn(folder, "");
			std::erase(names, ".placeholder");
			if(!names.empty()) scripts.push_back(files::nameOf(folder) + ": " + briefList::of(names));
		}

		void addFile(const std::string& path, const std::string& owner) {
			if(!files::exists(path)) {
				absent.push_back(path);
			} else if(!files::isReadable(path)) {
				unreadable.push_back(shownPath::of(path) + " (permission denied)");
			} else {
				ownersByCrontab[path] = owner;
			}
		}

		void addSystemFolder(const std::string& folder) {
			for(const std::string& name : filesIn(folder, "")) {
				if(regex::matches(LEFTOVER_NAME, name)) continue;
				const std::string path = folder + "/" + name;
				addFile(path, "");
				if(ownersByCrontab.has(path) && !regex::matches(DEBIAN_NAME, name)) skippedByDebian.push_back(path);
			}
		}

		void addSpool(const std::string& folder) {
			const Strings names = filesIn(folder,
				"; each user's crontab is in it, yours included, and only root and the crontab program can read it");
			for(const std::string& name : names) addFile(folder + "/" + name, name);
		}

		// The names of the files in a folder; one that is absent is recorded.
		Strings filesIn(const std::string& folder, const std::string& meaning) {
			if(!files::exists(folder)) {
				absent.push_back(folder);
				return {};
			}
			Strings names = namesIn(folder, meaning);
			std::erase_if(names, [&](const std::string& name) { return !files::isFile(folder + "/" + name); });
			return names;
		}

		// The names in a folder; one that cannot be read is recorded, with what that means.
		Strings namesIn(const std::string& folder, const std::string& meaning) {
			const std::optional<Strings> names = files::names(folder);
			if(!names) unreadable.push_back(shownPath::of(folder) + " (" + files::lastProblem() + meaning + ")");
			return names.value_or(Strings());
		}
	};

	// The instant runs are counted from, and a note saying so when it is not now.
	struct startingTime {
		long long epoch = wallClock::now();
		std::string note;
	};

	// A time that names no zone is read as UTC.
	startingTime startingFrom(const flagValues& flags) {
		startingTime start;
		if(!flags.has("--from")) return start;
		const std::string given = flags.text("--from");
		start.epoch = timeReading::of(given, "UTC", start.epoch).epoch;
		start.note = "next runs are counted from " + wallClock::format("Y-m-d H:i", start.epoch, "UTC")
			+ " UTC (from '" + given + "'; a time naming no zone is read as UTC), not from now";
		return start;
	}

	std::string locationOf(const cronEntry& entry) {
		return shownPath::of(entry.source) + ":" + std::to_string(entry.line);
	}

	std::string summaryLine(const CronEntries& entries, const std::string& machineZone, long long now) {
		if(entries.empty()) return "no cron entries in the files cron reads";
		std::set<std::string> sources;
		const cronEntry* soonest = nullptr;
		for(const cronEntry& entry : entries) {
			sources.insert(entry.source);
			if(entry.next && (soonest == nullptr || *entry.next < *soonest->next)) soonest = &entry;
		}
		const std::string summary = quantity::of(entries.size(), "cron entry", "cron entries")
			+ " in " + quantity::of(sources.size(), "file", "files") + "; schedules read in " + machineZone
			+ ", the machine's zone, unless a CRON_TZ or TZ line says otherwise";
		if(soonest == nullptr) return summary + ".";
		return summary + "; the next to run is " + locationOf(*soonest) + ", in " + duration::age(*soonest->next - now) + ".";
	}

	std::string whenText(const cronEntry& entry, long long now) {
		if(entry.schedule.isAtBoot()) return "next at the next boot";
		if(!entry.next) return "never runs: no date has this day and month";
		const long long run = *entry.next;
		const std::string shownZone = zoneLookup::shownZone();
		std::string when = "next " + wallClock::format("Y-m-d H:i", run, "UTC") + " UTC";
		if(!zoneLookup::isUtc(shownZone)) when += " = " + wallClock::format("Y-m-d H:i T", run, shownZone);
		const bool hasOwnZone = !entry.zone.empty() && !zoneLookup::isUtc(entry.zone) && entry.zone != shownZone;
		if(hasOwnZone) when += " = " + wallClock::format("H:i T", run, entry.zone) + " " + entry.zone;
		std::string unknownZone;
		if(entry.zone.empty()) unknownZone = "; its CRON_TZ or TZ line names no known zone, so it is read in UTC";
		return when + " (in " + duration::age(run - now) + unknownZone + ")";
	}

	// "/etc/crontab:3 (root) */5 * * * *: every 5 minutes", then its next run and command.
	void printEntry(const cronEntry& entry, long long now) {
		if(entry.source != STDIN) ftReport::file(entry.source);
		const std::string location = locationOf(entry);
		const std::string head = location + " (" + entry.user + ") " + entry.timing + ": ";
		std::string next;
		if(entry.next) next = wallClock::format(ISO_UTC, *entry.next, "UTC");
		const std::string record = text::join("\t", {next, location, entry.user, entry.timing, entry.command}) + "\n";
		if(!entry.problem.empty()) {
			ftReport::row("! " + head + entry.problem + "; cron skips this line\n", record);
			return;
		}
		ftReport::row(head + entry.schedule.words() + "\n  " + whenText(entry, now) + ": "
			+ utf8Text::clipped(entry.command, COMMAND_CLIP) + "\n", record);
	}

	// The crontab the call names, in place of cron's own files. It is the file's owner's, or the caller's for stdin.
	std::optional<crontab> crontabNamed(const parsedArguments& parsed) {
		const Strings& paths = parsed.positional;
		const bool readsInput = parsed.flags.has("--stdin");
		if(paths.size() > 1 || (readsInput && !paths.empty())) fail(USAGE);
		if(readsInput) return crontab{STDIN, procTable::userName(::geteuid()), text::split("\n", console::input())};
		if(paths.empty()) return std::nullopt;
		const std::string& path = paths[0];
		const std::string hidden = hiddenPath::because(path);
		if(!hidden.empty()) fail("cannot read " + shownPath::of(path) + ": " + hidden);
		const std::optional<struct stat> found = files::status(path);
		if(!found) fail("no such file: " + shownPath::of(path));
		if(files::isFolder(path)) {
			fail("this is a folder, and a file is needed: " + shownPath::of(path)
				+ "; given no file, ft cron reads /etc/cron.d and lists the scripts in cron.daily and its siblings");
		}
		if(!files::isFile(path)) fail("this is no regular file: " + shownPath::of(path) + "; --stdin reads a pipe");
		const std::optional<std::string> content = files::read(path);
		if(!content) fail("cannot read " + shownPath::of(path) + ": " + files::lastProblem());
		return crontab{path, procTable::userName(found->st_uid), text::split("\n", *content)};
	}

	// Its entries as cron's own files are reported, and a note saying whether its lines were read with a user field.
	int reportGiven(crontab given, const std::string& machineZone, const startingTime& start) {
		std::string fieldNote = "read as " + given.owner + "'s own crontab: no user field after each schedule";
		if(cronFile::hasUserField(given)) {
			given.owner = "";
			fieldNote = "read as a system crontab: each schedule is followed by the user it runs as";
		}
		const CronEntries entries = cronFile::entriesOf(given, machineZone, start.epoch);
		if(entries.empty()) return ftReport::noResult("no cron entries in " + shownPath::of(given.source));
		ftReport::verdict(summaryLine(entries, machineZone, start.epoch));
		for(const cronEntry& entry : entries) printEntry(entry, start.epoch);
		if(!start.note.empty()) ftReport::note(start.note);
		ftReport::note(fieldNote);
		return FT_OK;
	}

	int reportSystem(const cronSources& sources, const std::string& machineZone, const startingTime& start) {
		CronEntries entries;
		for(const auto& [path, owner] : sources.ownersByCrontab) {
			const crontab table = {path, owner, text::split("\n", files::read(path).value_or(""))};
			for(cronEntry& entry : cronFile::entriesOf(table, machineZone, start.epoch)) {
				entries.push_back(std::move(entry));
			}
		}
		const std::string summary = summaryLine(entries, machineZone, start.epoch);
		std::string absent;
		if(!sources.absent.empty()) absent = "not present: " + briefList::ofPaths(sources.absent);
		if(entries.empty() && sources.scripts.empty() && sources.unreadable.empty()) {
			if(absent.empty()) return ftReport::noResult(summary);
			return ftReport::noResult(summary + "; " + absent);
		}
		ftReport::verdict(summary);
		if(!start.note.empty()) ftReport::note(start.note);
		for(const cronEntry& entry : entries) printEntry(entry, start.epoch);
		for(const std::string& path : sources.skippedByDebian) {
			ftReport::note("Debian's cron skips " + shownPath::of(path)
				+ ", as its name holds more than letters, digits, - and _; cronie runs it");
		}
		for(const std::string& line : sources.scripts) ftReport::label(line + "\n");
		for(const std::string& place : sources.unreadable) ftReport::note("could not read: " + place);
		if(!absent.empty()) ftReport::label(absent + "\n");
		if(entries.empty()) return FT_NO_MATCH;
		return FT_OK;
	}

	// Scheduled jobs read from cron's own files: /etc/crontab, /etc/cron.d and the per-user spool. Each entry's schedule
	// is put in words, with its next run in UTC and in the user's own zone.
	class cronCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};
}

commands::Made commands::cron() {
	return std::make_unique<cronCommand>();
}

std::string cronCommand::name() const {
	return "cron";
}

std::string cronCommand::summary() const {
	return "scheduled cron jobs, each in words with its next run in UTC and in your own zone";
}

std::string cronCommand::helpText() const {
	return USAGE + "\n\n"
		"Reads /etc/crontab, /etc/cron.d/* and the per-user crontabs in /var/spool/cron, for which no\n"
		"crontab program is needed, and prints each entry with its schedule in words, its next run (by\n"
		"a CRON_TZ line, else a TZ line) in UTC and in your own zone, which is FT_ZONE, else \"zone\" in the\n"
		"settings file, else this machine's, and its command; then the scripts in /etc/cron.daily and its\n"
		"siblings, and every place it could not read. It says which files in /etc/cron.d Debian's cron\n"
		"skips for their names and cronie runs. A crontab file, or --stdin, is read instead of\n"
		"those; it has a user field when every entry names an account after its schedule. --from counts\n"
		"the next runs from that moment instead of now. A day of the month and a day of the week both\n"
		"restricted run on either, as cron does. When the clock changes, a fixed time that is skipped runs\n"
		"right after the change, and one that comes twice runs once.\n\n"
		+ argParser::optionsHelp(spec());
}

Json cronCommand::spec() const {
	return Json::object({
		{"tool", "cron"},
		{"input", "stdin"},
		{"data", "next run ISO, location, user, timing, command"},
		{"examples", Json::list({Json::object({{"args", Json::list({"--root", "{dir}"})}, {"expect", "noResult"}})})},
		{"description", "Cron jobs (crontab -l, /etc/crontab, /etc/cron.d, spool), "
			"or a crontab from file or stdin: each entry with "
			"file:line, user, schedule in words, next run (UTC and the user's zone) and command. "
			"from= counts from that instant."},
		{"params", Json::object({
			{"file", Json::object({{"type", "string"}, {"cli", "positional"}, {"path", true},
				{"description", "A crontab file to read instead of the system's"}})},
			{"stdin", Json::object({{"type", "string"}, {"cli", "stdin"}, {"flag", "--stdin"},
				{"description", "Crontab text, in place of file"}})},
			{"from", Json::object({{"type", "string"}, {"cli", "--from"}, {"placeholder", "time"}, {"bare", true},
				{"description", "Count next runs from this time (default now)"}})},
			{"root", Json::object({{"type", "string"}, {"cli", "--root"}, {"placeholder", "dir"}, {"mcp", false},
				{"description", "Read the cron files under this folder instead of / (for tests)"}})},
		})},
		{"okExits", Json::list({FT_OK, FT_NO_MATCH})},
		{"records", true},
	});
}

int cronCommand::run(const Strings& arguments) {
	const parsedArguments parsed = argParser::parseSpec(spec(), arguments);
	const std::string machineZone = zoneLookup::machineName();
	const startingTime start = startingFrom(parsed.flags);
	const std::optional<crontab> given = crontabNamed(parsed);
	if(given) return reportGiven(*given, machineZone, start);
	const std::string root = text::trimRight(parsed.flags.text("--root", "/"), "/") + "/";
	return reportSystem(cronSources(root), machineZone, start);
}
