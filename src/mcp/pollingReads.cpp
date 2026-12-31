#include "callAdvisor.h"
#include "files.h"
#include "givenValue.h"
#include "orderedMap.h"
#include "regex.h"
#include "toolMentions.h"
#include "wallClock.h"
#include "wholeWord.h"

#include <functional>
#include <limits>

namespace {
	// Two reads of a file's end closer than this are a poll, not two separate questions.
	constexpr double POLL_SECONDS = 60;
	// A file changed within this long is still being written, so there is something to wait for.
	constexpr double WRITTEN_SECONDS = 60;
	// Past this size a file's lines are not counted to see whether a range reaches its end.
	constexpr long long COUNTED_BYTES = 8388608;
	// The ft_show options that narrow a read; with files=[...] they apply to each file.
	const Strings RANGE_OPTIONS = {"start", "end", "last", "bytes", "around", "from", "to", "map"};

	struct fileStamp {
		long long size = 0;
		long long modified = 0;

		bool operator==(const fileStamp&) const = default;
	};

	fileStamp stampOf(const std::string& file) {
		return {files::size(file), files::modified(file)};
	}

	// The highest count for a file too big to count, or gone, and for a pipe or a device, which may never come to an end,
	// so no range is taken to reach its end.
	long long countedLines(const std::string& file) {
		if(!files::isFile(file) || files::size(file) > COUNTED_BYTES) return std::numeric_limits<long long>::max();
		const std::string content = files::read(file).value_or("");
		const long long lines = text::countOf(content, "\n");
		if(content.empty() || content.back() == '\n') return lines;
		return lines + 1;
	}

	// The lines of the files the call of this thread names, each counted once however many ranges of it are read.
	std::unordered_map<std::string, long long>& countsOfCall() {
		thread_local std::unordered_map<std::string, long long> counts;
		return counts;
	}

	long long lineCount(const std::string& file) {
		const auto [entry, isNew] = countsOfCall().try_emplace(file, 0);
		if(isNew) entry->second = countedLines(file);
		return entry->second;
	}

	// A map counts lines without showing them, and a block or a span ends where its text does; any other read
	// reaches the end unless its last line stops short of the file's.
	bool reachesEnd(const Json& read, const std::string& file) {
		if(read["map"].truthy() || !read["around"].isNull() || !read["to"].isNull()) return false;
		if(!read["last"].isNull()) return true;
		if(!read["bytes"].isNull()) return text::startsWith(read["bytes"].text(), "-");
		return read["end"].isNull() || read["end"].integer() >= lineCount(file);
	}

	// Each read of an ft_show call as {file, range options}: file and each of files with the call's own range,
	// then each of reads.
	Json::List showReads(const Json& arguments) {
		Json range = Json::object();
		for(const std::string& option : RANGE_OPTIONS) {
			if(!arguments[option].isNull()) range[option] = arguments[option];
		}
		Json::List named = givenValue::list(arguments["files"]);
		named.push_back(arguments["file"]);
		Json::List reads;
		for(const Json& file : named) reads.push_back(range.with(Json::object({{"file", file}})));
		for(const Json& read : calledWith::readsIn(arguments)) reads.push_back(read);
		return reads;
	}

	Json::List readsOf(const std::string& tool, const Json& arguments) {
		if(tool == "ft_tail") return {Json::object({{"file", arguments["file"]}, {"last", 1}})};
		if(tool == "ft_show") return showReads(arguments);
		Json::List reads;
		if(tool != "ft_grep") return reads;
		for(const Json& file : givenValue::list(arguments["files"])) reads.push_back(Json::object({{"file", file}}));
		return reads;
	}

	// What an ft_grep call looks for as a bare PCRE, since ft_wait takes none of its options; '' when the call says
	// only which lines it does not want, and for a call with no pattern.
	std::string patternOf(const Json& arguments) {
		std::string pattern = arguments["pattern"].text();
		if(pattern.empty() || arguments["invert"].truthy()) return "";
		if(arguments["fixed"].truthy()) pattern = regex::quoted(pattern);
		if(arguments["word"].truthy()) pattern = wholeWord::pattern(pattern);
		if(arguments["ignore_case"].truthy()) pattern = "(?i)" + pattern;
		return pattern;
	}

	std::string waitCall(const std::string& file, const Json& arguments) {
		std::string line = patternOf(arguments);
		if(line.empty()) line = "<a PCRE for the line you expect>";
		return "ft_wait line=" + Json(line).plain() + " in=" + Json(file).plain();
	}

	// The files a call, or a step of a pipe, reads through to their end, each with the ft_wait call that waits for a line
	// of it. A folder searched has none. Only the files asked about are looked into.
	orderedMap<std::string, std::string> filesReadToEnd(const std::string& tool, const Json& arguments,
		const std::function<bool(const std::string&)>& isAskedAbout) {
		orderedMap<std::string, std::string> read;
		for(const calledWith::call& call : calledWith::calls(tool, arguments)) {
			for(const Json& entry : readsOf(call.tool, call.arguments)) {
				for(const std::string& file : calledWith::resolved({entry["file"]}, call.arguments)) {
					if(read.has(file) || calledWith::isGlob(file) || files::isFolder(file)) continue;
					if(isAskedAbout(file) && reachesEnd(entry, file)) read[file] = waitCall(file, call.arguments);
				}
			}
		}
		return read;
	}

	// The files an ft_wait watched. The read after it looks at what it waited for, so it is no poll.
	Strings filesWaitedFor(const std::string& tool, const Json& arguments) {
		Strings files;
		for(const calledWith::call& call : calledWith::calls(tool, arguments)) {
			if(call.tool != "ft_wait") continue;
			const Json& given = call.arguments;
			givenValue::append(files, calledWith::resolved({given["in"], given["file"], given["change"]}, given));
		}
		return files;
	}

	// Reading a file through to its end again, while something else is writing it, is a poll: the model is waiting
	// for a line to appear and pays a turn per look. The second such read ends with the ft_wait call that waits for the
	// line in one call. Only a file that changed between the two reads counts: reading a file nobody is writing again is
	// a second question. A poll is told each ft_wait call once.
	class pollingReads : public callAdvisor {
	public:
		explicit pollingReads(const callAdvisors::Written& written) : written(written) {}

		void beforeCall(const std::string&, const Json&) override {
			countsOfCall().clear();
		}

		Strings notesFor(const std::string& tool, const Json& arguments) override {
			if(toolMentions::isHidden("wait")) return {};
			const double now = wallClock::preciseNow();
			const Strings waitedFor = filesWaitedFor(tool, arguments);
			const auto isPoll = [&](const std::string& file) {
				return !text::isOneOf(file, waitedFor) && isPolled(file, now);
			};
			Strings notes;
			for(const auto& [file, call] : filesReadToEnd(tool, arguments, isPoll)) {
				if(text::isOneOf(call, ends[file].waitCallsTold)) continue;
				notes.push_back(text::format("this file's end was read %.0fs ago too; to wait for a line, ONE call "
					"waits and answers when it appears: %s (timeout=60 for longer)",
					now - ends[file].at, call.c_str()));
			}
			return notes;
		}

		void remember(const std::string& tool, const Json& arguments) override {
			for(const std::string& file : filesWaitedFor(tool, arguments)) ends.erase(file);
			const double now = wallClock::preciseNow();
			std::erase_if(ends, [&](const auto& read) { return now - read.second.at > POLL_SECONDS; });
			const auto isAny = [](const std::string&) { return true; };
			for(const auto& [file, call] : filesReadToEnd(tool, arguments, isAny)) {
				const bool polled = isPolled(file, now);
				endRead& end = ends[file];
				if(polled) end.waitCallsTold.push_back(call);
				end.at = now;
				end.stamp = stampOf(file);
			}
		}

	private:
		// The last read of a file's end, and the ft_wait calls its poll has been told.
		struct endRead {
			double at = 0;
			fileStamp stamp;
			Strings waitCallsTold;
		};

		callAdvisors::Written written;
		std::unordered_map<std::string, endRead> ends;

		// Its end read lately, and something other than ft writing it since.
		bool isPolled(const std::string& file, double now) const {
			const auto end = ends.find(file);
			if(end == ends.end() || now - end->second.at > POLL_SECONDS) return false;
			const fileStamp stamp = stampOf(file);
			const bool isBeingWritten = static_cast<double>(stamp.modified) >= now - WRITTEN_SECONDS
				&& !written->wroteLast(file);
			return isBeingWritten && stamp != end->second.stamp;
		}
	};
}

callAdvisors::Made callAdvisors::pollingReads(const Written& written) {
	return std::make_unique<::pollingReads>(written);
}
