#include "argParser.h"
#include "commands.h"
#include "fail.h"
#include "files.h"
#include "flagsOnly.h"
#include "ftReport.h"
#include "processLimits.h"
#include "processSubject.h"
#include "wording.h"

#include <algorithm>

namespace {
	constexpr double NEAR_SHARE = 0.8;
	const std::string OPEN_FILES = "open files";
	// The limits /proc/<pid>/status shows the use of, by the status field that holds it.
	const orderedMap<std::string, std::string> STATUS_USE = {{"address space", "VmSize"}, {"stack size", "VmStk"},
		{"locked memory", "VmLck"}};

	using Limits = std::vector<processLimits::limit>;
	// By limit name.
	using Use = orderedMap<std::string, long long>;

	// The process limit counts every thread its user runs, not the processes of this one.
	long long threadsOfOwner(long long pid) {
		const std::optional<long long> owner = procTable::uidOf(pid);
		long long threads = 0;
		for(const long long other : procTable::pids()) {
			if(procTable::uidOf(other) != owner) continue;
			const std::optional<runningProcess> process = procTable::withoutCommand(other);
			if(process) threads += process->threads;
		}
		return threads;
	}

	// What the process uses of the limits /proc can measure. Another user's process hides its descriptors, so
	// then open files is left out.
	Use useOf(long long pid) {
		Use use;
		const std::optional<std::vector<long long>> descriptors = procTable::descriptors(pid);
		if(descriptors) use[OPEN_FILES] = static_cast<long long>(descriptors->size());
		use["processes"] = threadsOfOwner(pid);
		const orderedMap<std::string, std::string> status = procTable::status(pid);
		for(const auto& [name, field] : STATUS_USE) {
			if(status.has(field)) use[name] = text::toInteger(status.get(field));
		}
		return use;
	}

	// The limits whose use is known first, in the order of their uses.
	Limits usedFirst(const Limits& limits, const Use& use) {
		Limits sorted;
		for(const std::string& name : use.keys()) {
			std::copy_if(limits.begin(), limits.end(), std::back_inserter(sorted),
				[&](const auto& limit) { return limit.name == name; });
		}
		std::copy_if(limits.begin(), limits.end(), std::back_inserter(sorted),
			[&](const auto& limit) { return !use.has(limit.name); });
		return sorted;
	}

	std::string amount(const std::string& value, const std::string& unit) {
		if(unit == "bytes" && text::isDigits(value)) return byteSize::label(text::toInteger(value));
		return value;
	}

	// "open files 1015 of 1024: near the limit" for each limit over NEAR_SHARE of its soft value.
	std::string verdict(const Limits& limits, const Use& use) {
		Strings near;
		for(const processLimits::limit& limit : limits) {
			if(!use.has(limit.name) || !text::isDigits(limit.soft)) continue;
			const long long used = use.get(limit.name);
			const long long soft = text::toInteger(limit.soft);
			if(soft == 0 || static_cast<double>(used) / static_cast<double>(soft) <= NEAR_SHARE) continue;
			near.push_back(limit.name + " " + amount(std::to_string(used), limit.unit) + " of " + amount(limit.soft, limit.unit)
				+ ": near the limit");
		}
		if(near.empty() && !use.has(OPEN_FILES)) return "no limit that could be measured is above 80% in use.";
		if(near.empty()) return "no limit is above 80% in use.";
		return text::join("; ", near) + ".";
	}

	std::string rowText(const std::string& name, const std::string& used,
		const std::string& soft, const std::string& hard) {
		return text::trimRight(text::format("%-17s %-9s %-10s %s", name.c_str(), used.c_str(), soft.c_str(), hard.c_str()))
			+ "\n";
	}

	void printLimit(const processLimits::limit& limit, const Use& use) {
		std::string used;
		std::string shownUse = "-";
		if(use.has(limit.name)) {
			used = std::to_string(use.get(limit.name));
			shownUse = amount(used, limit.unit);
		}
		ftReport::row(rowText(limit.name, shownUse, amount(limit.soft, limit.unit), amount(limit.hard, limit.unit)),
			text::join("\t", {limit.name, used, limit.soft, limit.hard}) + "\n");
	}

	// A process's resource limits beside what it uses of them, which /proc/<pid>/limits alone does not say: a
	// server failing with "too many open files" sits near its soft limit long before it fails.
	class limitsCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};
}

commands::Made commands::limits() {
	return std::make_unique<limitsCommand>();
}

std::string limitsCommand::name() const {
	return "limits";
}

std::string limitsCommand::summary() const {
	return "a process's resource limits beside what it uses of each";
}

std::string limitsCommand::helpText() const {
	return "usage: ft limits [--pid <n>]\n\n"
		"Prints the soft and hard limits from /proc/<pid>/limits beside the use /proc shows: open\n"
		"files (entries in /proc/<pid>/fd), processes (threads of its user), address space, stack\n"
		"and locked memory, opening with a sentence for each limit over 80% in use. The default\n"
		"process is this session's top process, whose limits its commands inherit.\n\n"
		+ argParser::optionsHelp(spec());
}

Json limitsCommand::spec() const {
	return Json::object({
		{"tool", "limits"},
		{"base", false},
		{"input", nullptr},
		{"data", "limit, in use, soft, hard"},
		{"examples", Json::list({
			Json::object({{"args", Json::list({"--pid", "{pid}"})}, {"needs", "sleeper"}, {"expect", "result"}}),
		})},
		{"description", "A process's resource limits beside its use (ulimit -a, /proc/<pid>/limits): "
			"open files, processes, memory and "
			"stack against soft and hard limits, with a warning over 80%. Default: this session's top process."},
		{"params", Json::object({
			{"pid", Json::object({{"type", "integer"}, {"cli", "--pid"}, {"placeholder", "n"},
				{"description", "The process (default: this session's top process)"}})},
		})},
		{"okExits", Json::list({FT_OK, FT_NO_MATCH})},
		{"records", true},
	});
}

int limitsCommand::run(const Strings& arguments) {
	const flagValues flags = flagsOnly::of(*this, arguments);
	procTable::requireProc("limits");
	const std::optional<runningProcess> process = processSubject::chosen(flags);
	if(!process) return processSubject::reportMissing(processSubject::askedPid(flags));
	const std::optional<Limits> limits = processLimits::of(process->pid);
	if(!limits) fail("cannot read " + procTable::pathOf(process->pid, "limits") + ": " + files::lastProblem());
	const Use use = useOf(process->pid);
	const Limits sorted = usedFirst(*limits, use);
	ftReport::verdict(processSubject::named(*process, flags) + ": " + verdict(sorted, use));
	ftReport::label(rowText("LIMIT", "IN USE", "SOFT", "HARD"));
	Strings unlimited;
	for(const processLimits::limit& limit : sorted) {
		if(!use.has(limit.name) && limit.soft == processLimits::UNLIMITED) {
			unlimited.push_back(limit.name);
		} else {
			printLimit(limit, use);
		}
	}
	if(!unlimited.empty()) ftReport::label("unlimited: " + text::join(", ", unlimited) + "\n");
	if(!use.has(OPEN_FILES)) {
		std::string reason = procTable::unreadableReason(process->pid);
		if(!procTable::isOwn(process->pid)) reason += ", and only that user and root may count them";
		ftReport::note("open files in use are not known: " + reason);
	}
	return FT_OK;
}
