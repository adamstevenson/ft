#include "programAnswer.h"

#include "process.h"
#include "wallClock.h"

#include <sys/resource.h>

namespace {
	std::string programsFolder;

	double secondsOf(const timeval& time) {
		return static_cast<double>(time.tv_sec) + static_cast<double>(time.tv_usec) / 1e6;
	}

	// Of every program this process started that has ended.
	double processorSecondsSoFar() {
		rusage used = {};
		::getrusage(RUSAGE_CHILDREN, &used);
		return secondsOf(used.ru_utime) + secondsOf(used.ru_stime);
	}

	void addLimit(std::string& limits, const std::string& flag, long long most) {
		if(most > 0) limits += "ulimit " + flag + " " + std::to_string(most) + "; ";
	}

	// The command held to the memory and the time of a processor the options allow it.
	Strings limited(const Strings& command, const programOptions& options) {
		std::string limits;
		addLimit(limits, "-v", options.addressSpaceKilobytes);
		addLimit(limits, "-d", options.dataKilobytes);
		addLimit(limits, "-t", options.processorLimit);
		if(limits.empty()) return command;
		Strings held = {"/bin/sh", "-c", limits + "exec \"$0\" \"$@\""};
		held.insert(held.end(), command.begin(), command.end());
		return held;
	}
}

void builtPrograms::setFolder(const std::string& folder) {
	programsFolder = folder;
}

const std::string& builtPrograms::folder() {
	return programsFolder;
}

std::string builtPrograms::path(const std::string& name) {
	return programsFolder + "/" + name;
}

programAnswer programAnswer::of(const Strings& command, const programOptions& options) {
	const double started = wallClock::preciseNow();
	const double usedBefore = processorSecondsSoFar();
	const process::result ran = process::run({.command = limited(command, options), .input = options.input,
		.folder = options.folder, .environment = options.environment, .timeout = options.timeout});
	programAnswer answer;
	answer.exit = ran.exit;
	answer.output = ran.output;
	answer.errors = ran.errors;
	answer.seconds = wallClock::preciseNow() - started;
	answer.processorSeconds = processorSecondsSoFar() - usedBefore;
	return answer;
}

programAnswer programAnswer::ofShell(const std::string& line, const programOptions& options) {
	return of({"/bin/sh", "-c", line}, options);
}

std::string programAnswer::verdict() const {
	return output.substr(0, output.find('\n'));
}

std::string programAnswer::rows() const {
	const std::size_t end = output.find('\n');
	if(end == std::string::npos) return "";
	return output.substr(end + 1);
}

Strings programAnswer::lines() const {
	return text::split("\n", text::trimRight(all(), "\n"));
}

Strings programAnswer::notes() const {
	const std::string label = "note: ";
	Strings notes;
	for(const std::string& line : text::split("\n", output)) {
		if(text::startsWith(line, label)) notes.push_back(line.substr(label.size()));
	}
	return notes;
}

Json programAnswer::json() const {
	return Json::parse(output).value;
}
