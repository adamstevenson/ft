#include "cappedRun.h"

#include "callCancel.h"
#include "exitStatus.h"
#include "fail.h"
#include "files.h"
#include "givenValue.h"
#include "numbers.h"
#include "openDescriptor.h"
#include "process.h"
#include "procTable.h"
#include "sandbox.h"
#include "temporaryFile.h"
#include "toolMentions.h"
#include "wallClock.h"
#include "wording.h"

#include <algorithm>
#include <fcntl.h>
#include <sys/stat.h>

namespace {
	// The access time, in 1970, an input file holds until a program reads it. The first read moves it, an empty
	// file's too. A filesystem mounted noatime never moves it, so there no file counts as read.
	constexpr time_t UNREAD = 1;
	const std::string CUT_LABEL = "output truncated: ";
	// About three years, which no call waits for, and few enough for every sum made with it.
	constexpr double LONGEST_TIMEOUT = 1e8;

	void markUnread(int descriptor) {
		const struct timespec times[2] = {{UNREAD, 0}, {0, UTIME_NOW}};
		::futimens(descriptor, times);
	}

	bool wasRead(const std::string& path) {
		const std::optional<struct stat> status = files::status(path);
		return status && status->st_atime != UNREAD;
	}

	void keepFirst(std::string& kept, long long& lost, std::string_view bytes) {
		const std::string_view fitting = bytes.substr(0, cappedRun::KEPT_LIMIT - kept.size());
		kept += fitting;
		lost += static_cast<long long>(bytes.size() - fitting.size());
	}

	void keepLast(std::string& kept, long long& cut, std::string_view bytes) {
		kept += bytes;
		const std::size_t excess = kept.size() - std::min(kept.size(), cappedRun::OUTPUT_LIMIT);
		kept.erase(0, excess);
		cut += static_cast<long long>(excess);
	}

	std::string bodyOf(const std::string& output, const std::string& errors) {
		if(output.empty() || errors.empty()) return output + errors;
		return text::trimRight(output, "\n") + "\n" + cappedRun::errorsSection(errors);
	}
}

// stdin is read from a file, which shows whether it was read.
cappedRun::capture cappedRun::of(const program& program) {
	callCancel::stopIfAsked();
	givenValue::refuseNullBytes(program.command);
	const std::string problem = program.tool + ": could not start " + program.command[0];
	const temporaryFile inputFile("ftmcp-in");
	if(inputFile.path().empty() || !files::write(inputFile.path(), program.input)) {
		fail(problem + ", as the file for its stdin could not be written: " + files::lastProblem());
	}
	const openDescriptor inputEnd(::open(inputFile.path().c_str(), O_RDONLY | O_CLOEXEC));
	if(inputEnd.get() < 0) fail(problem + ", as the file for its stdin could not be read");
	markUnread(inputEnd.get());
	Strings variables = {"PATH=" + process::environmentValue("PATH"), "HOME=" + process::environmentValue("HOME")};
	givenValue::append(variables, sandbox::variables());
	givenValue::append(variables, program.environment);
	capture capture;
	const double started = wallClock::preciseNow();
	const process::result ran = process::run({
		.command = program.command,
		.folder = program.folder,
		.environment = variables,
		.timeout = static_cast<double>(program.timeout),
		.stop = procTable::stopTree,
		.inputFile = inputEnd.get(),
		.leadsGroup = true,
		.takeOutput = [&](std::string_view bytes) { keepFirst(capture.output, capture.outputLost, bytes); },
		.takeErrors = [&](std::string_view bytes) { keepLast(capture.errors, capture.errorsCut, bytes); },
	});
	if(!ran.started) fail(problem + ": " + files::lastProblem());
	capture.seconds = wallClock::preciseNow() - started;
	capture.exit = ran.exit;
	capture.signal = ran.signal;
	capture.timedOut = ran.timedOut;
	capture.missedInput = program.input.empty() && wasRead(inputFile.path());
	return capture;
}

std::string cappedRun::onPath(const std::string& tool, const std::string& name) {
	const std::string path = process::find(name);
	if(path.empty()) fail(tool + ": " + name + " is not on PATH");
	return path;
}

long long cappedRun::timeoutIn(const Json& arguments) {
	const double asked = givenValue::real(arguments, "timeout", DEFAULT_TIMEOUT);
	return static_cast<long long>(std::max(1.0, std::min(asked, LONGEST_TIMEOUT)));
}

std::string cappedRun::statusLine(const capture& capture, long long timeout) {
	std::string status = exitStatus::described(capture.exit);
	if(capture.timedOut) status = killedAfter(timeout);
	return status + timing(capture, timeout);
}

std::string cappedRun::killedAfter(long long timeout) {
	return "KILLED after " + std::to_string(timeout) + " seconds";
}

std::string cappedRun::timing(const capture& capture, long long timeout) {
	return " (" + numbers::roundedText(capture.seconds, 2) + "s, timeout " + std::to_string(timeout) + "s)";
}

ftResult cappedRun::result(const std::string& status, const capture& capture) {
	ftResult result;
	result.verdict = status;
	const std::string shown = capture.output.substr(0, utf8Text::charStart(capture.output, OUTPUT_LIMIT));
	result.body = bodyOf(shown, capture.errors);
	result.data = capture.output;
	result.errors = capture.errors;
	result.isCut = shown.size() < capture.output.size();
	if(result.isCut) {
		const long long cut = static_cast<long long>(capture.output.size() - shown.size()) + capture.outputLost;
		result.notes.push_back(CUT_LABEL + std::to_string(cut) + " more bytes of stdout were cut; a filter on this call"
			+ toolMentions::advice(", or a next ft_pipe step,") + " reads them too");
	}
	result.lostBytes = capture.outputLost;
	if(result.lostBytes > 0) result.notes.push_back(lostWords(result.lostBytes));
	if(capture.errorsCut > 0) {
		result.notes.push_back("stderr truncated: " + std::to_string(capture.errorsCut) + " earlier bytes of it were cut");
	}
	result.exit = capture.exit;
	result.missedInput = capture.missedInput;
	return result;
}

ftResult cappedRun::uncut(ftResult result) {
	if(!result.isCut) return result;
	result.isCut = false;
	result.body = bodyOf(result.data, result.errors);
	std::erase_if(result.notes, [](const std::string& note) { return text::startsWith(note, CUT_LABEL); });
	return result;
}

std::string cappedRun::lostWords(long long lostBytes) {
	return "only the first " + byteSize::label(static_cast<long long>(KEPT_LIMIT)) + " of stdout were kept, and the "
		+ std::to_string(lostBytes) + " bytes after them are lost";
}

std::string cappedRun::errorsSection(const std::string& errors) {
	const long long lines = text::countOf(text::trimRight(errors, "\n"), "\n") + 1;
	return "stderr (" + quantity::of(lines, "line", "lines") + "):\n" + errors;
}
