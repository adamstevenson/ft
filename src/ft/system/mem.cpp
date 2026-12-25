#include "argParser.h"
#include "commands.h"
#include "fail.h"
#include "flagsOnly.h"
#include "ftReport.h"
#include "memoryInfo.h"
#include "processSubject.h"
#include "wallClock.h"
#include "wording.h"

#include <algorithm>
#include <array>
#include <numeric>
#include <unistd.h>

namespace {
	constexpr long long DEFAULT_LIMIT = 10;
	constexpr std::size_t COMMAND_CLIP = 120;
	const Strings BREAKDOWN_FIELDS = {"VmRSS", "RssAnon", "RssFile", "RssShmem", "VmSwap", "VmHWM", "VmSize", "Threads"};

	// Every process but this one, the most resident memory first.
	Processes byResidentMemory() {
		Processes processes = procTable::withCommands();
		std::erase_if(processes, [](const runningProcess& process) { return process.pid == ::getpid(); });
		std::stable_sort(processes.begin(), processes.end(), [](const runningProcess& left, const runningProcess& right) {
			return left.residentBytes > right.residentBytes;
		});
		return processes;
	}

	std::string oomWarning(const runningProcess& largest) {
		return "under 5% of memory is available: the kernel's OOM killer may soon end a process, most likely the largest, "
			+ processSubject::of(largest) + " at " + byteSize::label(largest.residentBytes);
	}

	// A percentage to a tenth, '?' when the total is not known.
	std::string shareOf(long long bytes, long long total) {
		if(total <= 0) return "?";
		return text::format("%.1f", 100 * static_cast<double>(bytes) / static_cast<double>(total));
	}

	const std::array<std::string, 5> HEADINGS = {"PID", "RESIDENT", "%MEM", "AGE", "COMMAND"};

	// The columns stand in the order of the headings.
	std::string rowText(const std::array<std::string, 5>& columns) {
		return text::format("%8s  %9s  %5s  %7s  ", columns[0].c_str(), columns[1].c_str(), columns[2].c_str(),
			columns[3].c_str()) + columns[4] + "\n";
	}

	int printLargest(const memoryInfo& memory, std::size_t limit) {
		ftReport::verdict(memory.sentence());
		Processes processes = byResidentMemory();
		if(memory.isNearOom() && !processes.empty()) ftReport::note(oomWarning(processes[0]));
		const std::string of = procTable::counted(processes.size());
		if(processes.size() > limit) processes.resize(limit);
		const long long held = std::accumulate(processes.begin(), processes.end(), 0LL,
			[](long long sum, const runningProcess& process) {
			return sum + process.residentBytes;
		});
		ftReport::label("the top " + std::to_string(processes.size()) + " of " + of
			+ " by resident memory, " + byteSize::label(held)
			+ " between them:\n");
		ftReport::label(rowText(HEADINGS));
		for(const runningProcess& process : processes) {
			const std::string pid = std::to_string(process.pid);
			ftReport::row(rowText({pid, byteSize::label(process.residentBytes),
				shareOf(process.residentBytes, memory.total), duration::age(wallClock::now() - process.started),
				utf8Text::clipped(process.command, COMMAND_CLIP)}),
				pid + "\t" + std::to_string(process.residentBytes) + "\t" + process.command + "\n");
		}
		return FT_OK;
	}

	// "pid 1234 (php …), up 3m02s: resident 25.1MB (anon 20.0MB, file 5.1MB, shared 0B), swap 0B, …"
	int printBreakdown(long long pid, const memoryInfo& memory) {
		const std::optional<runningProcess> process = procTable::byPid(pid);
		if(!process) return processSubject::reportMissing(pid);
		const orderedMap<std::string, std::string> status = procTable::status(pid);
		const auto size = [&](const std::string& field) -> std::string {
			if(!status.has(field)) return "?";
			return byteSize::label(text::toInteger(status.get(field)));
		};
		ftReport::verdict(processSubject::of(*process) + ", up " + duration::age(wallClock::now() - process->started)
			+ ": resident " + size("VmRSS") + " (anon " + size("RssAnon") + ", file " + size("RssFile")
			+ ", shared " + size("RssShmem") + "), swap " + size("VmSwap") + ", peak "
			+ size("VmHWM") + ", virtual " + size("VmSize") + ", "
			+ quantity::of(text::toInteger(status.get("Threads")), "thread", "threads") + ", "
			+ shareOf(text::toInteger(status.get("VmRSS")), memory.total) + "% of memory, OOM score "
			+ text::trim(procTable::content(pid, "oom_score").value_or("")));
		std::string record;
		for(const std::string& field : BREAKDOWN_FIELDS) record += field + "\t" + status.get(field) + "\n";
		ftReport::row("", record);
		return FT_OK;
	}

	// How memory is spent: the machine's available memory and swap, the processes holding the most, or one
	// process's breakdown.
	class memCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};
}

commands::Made commands::mem() {
	return std::make_unique<memCommand>();
}

std::string memCommand::name() const {
	return "mem";
}

std::string memCommand::summary() const {
	return "memory available, the processes holding the most, or one process's breakdown";
}

std::string memCommand::helpText() const {
	return "usage: ft mem [--limit <n>] [--pid <n>]\n\n"
		"Prints available memory and swap from /proc/meminfo in one sentence, warns when under 5%\n"
		"is available, then the processes with the most resident memory. --pid breaks one process\n"
		"down from /proc/<pid>/status: resident (anon, file, shared), swap, peak, virtual, threads.\n\n"
		+ argParser::optionsHelp(spec());
}

Json memCommand::spec() const {
	return Json::object({
		{"tool", "mem"},
		{"base", false},
		{"input", nullptr},
		{"data", "pid, resident bytes, command; with pid: field, value"},
		{"examples", Json::list({Json::object({{"args", Json::list({"--limit", "3"})}, {"expect", "result"}})})},
		{"description", "Memory (free -h, ps --sort=-rss): "
			"available memory and swap in a sentence, then the top processes by resident "
			"memory; pid=N breaks one process down (resident, swap, peak, threads, OOM score)."},
		{"params", Json::object({
			{"limit", Json::object({{"type", "integer"}, {"cli", "--limit"}, {"placeholder", "n"},
				{"description", "How many processes to list (default " + std::to_string(DEFAULT_LIMIT) + ")"}})},
			{"pid", Json::object({{"type", "integer"}, {"cli", "--pid"}, {"placeholder", "n"},
				{"description", "Break down this one process instead"}})},
		})},
		{"okExits", Json::list({FT_OK, FT_NO_MATCH})},
		{"records", true},
	});
}

int memCommand::run(const Strings& arguments) {
	const flagValues flags = flagsOnly::of(*this, arguments);
	procTable::requireProc("mem");
	const memoryInfo memory = memoryInfo::read();
	if(flags.has("--pid")) return printBreakdown(processSubject::askedPid(flags), memory);
	return printLargest(memory, static_cast<std::size_t>(std::max(1LL, flags.integer("--limit", DEFAULT_LIMIT))));
}
