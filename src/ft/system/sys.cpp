#include "argParser.h"
#include "commands.h"
#include "diskSpace.h"
#include "fail.h"
#include "files.h"
#include "flagsOnly.h"
#include "ftReport.h"
#include "givenPath.h"
#include "memoryInfo.h"
#include "mountTable.h"
#include "numbers.h"
#include "procTable.h"
#include "process.h"
#include "regex.h"
#include "shownPath.h"
#include "wallClock.h"
#include "wording.h"

#include <algorithm>
#include <cstdlib>
#include <sys/utsname.h>

namespace {
	const Strings PROGRAMS = {"php", "node", "git", "mysql"};
	// A --version that hangs (a wrapper waiting on a daemon) must not hold up the rest.
	constexpr double VERSION_SECONDS = 5;
	const Strings CONTAINER_MARKERS = {"/.dockerenv", "/run/.containerenv"};
	const std::string CONTAINER_CGROUP = "~docker|kubepods|containerd|lxc|libpod~";
	const std::string OS_NAME = "~^PRETTY_NAME=\"?([^\"\\n]*)~m";
	const std::string PROCESSOR = "~^processor\\s*:~m";
	const std::string CPU_MODEL = "~^(?:model name|Hardware|cpu model)\\s*:\\s*(.+)$~m";
	// mysql names its server's version after Distrib, beside its client's own.
	const std::string DISTRIB_VERSION = "~Distrib ([\\d.]+[\\w.-]*)~";
	const std::string VERSION = "\\d+(?:\\.\\d+)+[\\w.+-]*";
	// The line in which a program names itself, which a warning with a path or a version in it may come before.
	const std::string NAMED_VERSION = "~^(?:PHP |v|git version |\\S*mysql\\s+Ver )(" + VERSION + ")~m";
	const std::string ANY_VERSION = "~(" + VERSION + ")~";

	std::string fileText(const std::string& path) {
		return files::read(path).value_or("");
	}

	std::string containerWords() {
		for(const std::string& marker : CONTAINER_MARKERS) {
			if(files::exists(marker)) return "in a container (" + marker + ")";
		}
		const std::optional<regex::match> named = regex::first(CONTAINER_CGROUP, fileText("/proc/1/cgroup"));
		if(named) return "in a container (" + (*named)[0] + " in /proc/1/cgroup)";
		return "no sign of a container";
	}

	void printSystem() {
		std::string os = "an unknown OS (no /etc/os-release)";
		const std::optional<regex::match> named = regex::first(OS_NAME, fileText("/etc/os-release"));
		if(named) os = (*named)[1];
		struct utsname machine = {};
		::uname(&machine);
		const std::string kernel = machine.release;
		const std::string container = containerWords();
		ftReport::verdict(os + "; kernel " + kernel + " " + machine.machine + "; " + container);
		ftReport::row("", "os\t" + os + "\nkernel\t" + kernel + "\ncontainer\t" + container + "\n");
	}

	void printCpus(const std::string& info, long long count) {
		std::string model = "model not named in /proc/cpuinfo";
		const std::optional<regex::match> named = regex::first(CPU_MODEL, info);
		if(named) model = text::trim((*named)[1]);
		const std::string cpus = std::to_string(count);
		ftReport::row("CPU: " + cpus + " x " + model + "\n", "cpus\t" + cpus + "\ncpu_model\t" + model + "\n");
	}

	void printLoad(long long cpus) {
		const Strings fields = text::split(" ", text::trim(fileText("/proc/loadavg")));
		if(fields.size() < 4) return;
		const std::string busy = numbers::roundedText(100 * text::toReal(fields[0]) / static_cast<double>(cpus), 0);
		const std::string tasks = fields[3].substr(fields[3].find('/') + 1);
		ftReport::row("load " + fields[0] + " " + fields[1] + " " + fields[2] + " (1, 5, 15 min) on "
			+ quantity::of(cpus, "CPU", "CPUs") + ": " + busy + "% busy; " + tasks + " tasks\n",
			"load_1m\t" + fields[0] + "\nload_5m\t" + fields[1] + "\nload_15m\t" + fields[2] + "\n");
	}

	void printUptime() {
		const long long seconds = text::toInteger(fileText("/proc/uptime"));
		ftReport::row("up " + duration::age(seconds) + ", since "
			+ wallClock::format("Y-m-d H:i", wallClock::now() - seconds, "UTC") + " UTC\n",
			"uptime_seconds\t" + std::to_string(seconds) + "\n");
	}

	void printDisk(const std::string& mount, const std::string& path, const diskSpace& space) {
		std::string holds;
		if(path != mount) holds = " (holds " + shownPath::of(path) + ")";
		ftReport::row("disk " + mount + holds + ": " + byteSize::label(space.free) + " free of "
			+ byteSize::label(space.size) + " (" + std::to_string(space.percentUsed()) + "% used)\n",
			"disk_free:" + mount + "\t" + std::to_string(space.free)
			+ "\ndisk_total:" + mount + "\t" + std::to_string(space.size) + "\n");
	}

	// Whether two mounts show one disk, as the bind mounts of a container do: the second would only repeat the numbers.
	// What is free on it changes a little between the two reads.
	bool isSameDisk(const diskSpace& one, const diskSpace& other) {
		return one.size == other.size && std::abs(one.free - other.free) <= one.size / 1000;
	}

	// / always, and the mount holding the path when that is another disk.
	void printDisks(const std::string& path) {
		const std::optional<diskSpace> top = diskSpace::of("/");
		if(top) printDisk("/", "/", *top);
		const std::optional<std::string> real = files::resolved(path);
		if(!real) return;
		const std::string mount = mountTable::holding(*real).point;
		const std::optional<diskSpace> space = diskSpace::of(mount);
		if(space && (!top || !isSameDisk(*space, *top))) printDisk(mount, *real, *space);
	}

	// "8.5.0" from a program's --version, or '' when it printed none.
	std::string versionOf(const std::string& path) {
		const process::result run = process::run({.command = {path, "--version"}, .timeout = VERSION_SECONDS});
		const std::string output = run.output + run.errors;
		for(const std::string& pattern : {DISTRIB_VERSION, NAMED_VERSION, ANY_VERSION}) {
			const std::optional<regex::match> version = regex::first(pattern, output);
			if(version) return (*version)[1];
		}
		return "";
	}

	void printVersions() {
		Strings found;
		Strings missing;
		std::string record;
		for(const std::string& name : PROGRAMS) {
			const std::string path = process::find(name);
			if(path.empty()) {
				missing.push_back(name);
				continue;
			}
			const std::string version = versionOf(path);
			found.push_back(text::trim(name + " " + version));
			record += "version:" + name + "\t" + version + "\n";
		}
		Strings parts;
		if(!found.empty()) parts.push_back(text::join(", ", found));
		if(!missing.empty()) parts.push_back("not on PATH: " + text::join(", ", missing));
		ftReport::row(text::join("; ", parts) + "\n", record);
	}

	// The machine in a few lines: what it runs, its size, how busy and how full it is, and the versions of the
	// usual programs.
	class sysCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};
}

commands::Made commands::sys() {
	return std::make_unique<sysCommand>();
}

std::string sysCommand::name() const {
	return "sys";
}

std::string sysCommand::summary() const {
	return "the machine in a few lines: OS, kernel, CPUs, memory, load, uptime, disk, versions";
}

std::string sysCommand::helpText() const {
	return "usage: ft sys [--path <dir>]\n\n"
		"Prints the OS (/etc/os-release), kernel, whether it runs in a container, CPU count and\n"
		"model, load against the CPUs, memory and swap, uptime, disk free for / and the mount\n"
		"holding --path (default: the current folder), and the php, node, git and mysql versions.\n\n"
		+ argParser::optionsHelp(spec());
}

Json sysCommand::spec() const {
	return Json::object({
		{"tool", "sys"},
		{"input", nullptr},
		{"data", "key, value"},
		{"examples", Json::list({Json::object({{"args", Json::list()}, {"expect", "result"}})})},
		{"description", "The machine in a few lines (uname, os-release, nproc, uptime, free, df): "
			"OS, kernel, container, CPUs, load, "
			"memory, uptime, disk for / and path, php/node/git/mysql versions."},
		{"params", Json::object({
			{"path", Json::object({{"type", "string"}, {"cli", "--path"}, {"placeholder", "dir"}, {"path", true},
				{"description", "Also the disk holding this folder"}})},
		})},
		{"records", true},
	});
}

int sysCommand::run(const Strings& arguments) {
	const flagValues flags = flagsOnly::of(*this, arguments);
	procTable::requireProc("sys");
	std::string path = files::currentFolder();
	if(flags.has("--path")) path = givenPath::existing(flags.text("--path"));
	printSystem();
	const std::string cpuInfo = fileText("/proc/cpuinfo");
	const long long cpus = std::max(1LL, regex::count(PROCESSOR, cpuInfo));
	printCpus(cpuInfo, cpus);
	printLoad(cpus);
	const memoryInfo memory = memoryInfo::read();
	ftReport::row(memory.sentence() + "\n", memory.records());
	printUptime();
	printDisks(path);
	printVersions();
	return FT_OK;
}
