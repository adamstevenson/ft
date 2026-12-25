#include "waitCondition.h"

#include "byteStream.h"
#include "commandPattern.h"
#include "fail.h"
#include "files.h"
#include "hash.h"
#include "hiddenPath.h"
#include "httpClient.h"
#include "patternLimit.h"
#include "portHolders.h"
#include "processSubject.h"
#include "regex.h"
#include "regexTools.h"
#include "shownPath.h"
#include "urlParts.h"
#include "wallClock.h"
#include "wording.h"

#include <algorithm>
#include <cmath>

namespace {
	constexpr std::size_t LARGEST_ARTIFACT = 1024;

	// The bytes ending in a newline, or '' when they are too many, empty or binary.
	std::string shownArtifact(const std::string& bytes) {
		if(bytes.empty() || bytes.size() > LARGEST_ARTIFACT || bytes.find('\0') != text::npos) return "";
		return text::trimRight(bytes, "\n") + "\n";
	}

	void refuseFolder(const std::string& path) {
		if(files::isFolder(path)) fail("--in takes a file to read lines from, and " + shownPath::of(path) + " is a folder");
	}

	std::string hiddenText(const std::string& path, const std::string& reason) {
		return shownPath::of(path) + " cannot be looked at: " + reason;
	}

	std::string sizeWords(const std::string& path) {
		if(files::isFolder(path)) return "a directory";
		return byteSize::exactWithin(files::size(path));
	}

	std::string describedPath(const std::string& path) {
		return sizeWords(path) + ", modified " + duration::ago(files::modified(path));
	}

	class appearingPath : public waitCondition {
	public:
		explicit appearingPath(const std::string& path) : path(path), existedAtStart(files::exists(path)) {}

		bool isMet() override {
			return files::exists(path);
		}

		std::string metText() const override {
			std::string happened = "appeared";
			if(existedAtStart) happened = "already exists";
			return shownPath::of(path) + " " + happened + " (" + sizeWords(path) + ")";
		}

		// A missing directory says the wait is on more than one file being written.
		std::string pendingText() const override {
			const std::string hidden = hiddenPath::because(path);
			if(!hidden.empty()) return hiddenText(path, hidden);
			const std::string folder = files::folderOf(path);
			const std::string text = shownPath::of(path) + " still does not exist";
			if(files::isFolder(folder)) return text;
			return text + ", nor does its directory " + shownPath::of(folder);
		}

		std::string artifact() const override {
			if(!files::isFile(path)) return "";
			return shownArtifact(files::readPart(path, 0, LARGEST_ARTIFACT + 1).value_or(""));
		}

	private:
		std::string path;
		bool existedAtStart;
	};

	class vanishingPath : public waitCondition {
	public:
		explicit vanishingPath(const std::string& path) : path(path) {}

		bool isMet() override {
			return !files::linkStatus(path) && hiddenPath::because(path).empty();
		}

		std::string metText() const override {
			return shownPath::of(path) + " is gone";
		}

		std::string pendingText() const override {
			const std::string still = shownPath::of(path) + " still exists (";
			if(files::exists(path)) return still + describedPath(path) + ")";
			const std::optional<std::string> target = files::linkTarget(path);
			if(target) return still + "a symlink to " + *target + ", which does not)";
			const std::string hidden = hiddenPath::because(path);
			if(hidden.empty()) return shownPath::of(path) + " went only after the last look";
			return hiddenText(path, hidden);
		}

	private:
		std::string path;
	};

	class changingPath : public waitCondition {
	public:
		explicit changingPath(const std::string& path)
			: path(path), hasStart(hiddenPath::because(path).empty()), before(stateOf(path)), after(before) {}

		// What a path was while it could not be looked at is not known, so the first state that can be read is the
		// start.
		bool isMet() override {
			if(!hiddenPath::because(path).empty()) return false;
			if(!hasStart) before = stateOf(path);
			hasStart = true;
			after = stateOf(path);
			return after != before;
		}

		std::string metText() const override {
			const std::string shown = shownPath::of(path);
			if(!before) return shown + " was created (" + sizeWords(path) + ")";
			if(!after) return shown + " was deleted";
			return shown + " changed: " + changeText() + ", modified " + wallClock::format("H:i:s", after->modified);
		}

		std::string pendingText() const override {
			const std::string hidden = hiddenPath::because(path);
			if(!hidden.empty()) return hiddenText(path, hidden);
			if(!before) return shownPath::of(path) + " still does not exist";
			return shownPath::of(path) + " unchanged (" + describedPath(path) + ")";
		}

	private:
		// Files up to this size are compared by content too: a rewrite at the same size can leave the modification time
		// where it was, on a filesystem that keeps whole seconds or when the time is set back.
		static constexpr long long HASHED_SIZE = 1048576;

		struct state {
			bool isFolder = false;
			long long size = 0;
			long long modified = 0;
			long long modifiedNanoseconds = 0;
			unsigned long long inode = 0;
			// '' for what is no file or is too large.
			std::string hash;

			bool operator==(const state& other) const = default;
		};

		std::string path;
		bool hasStart;
		std::optional<state> before;
		std::optional<state> after;

		// The contents are read before the size: a write between the two then shows as the new size it is, not as new
		// contents at the old size.
		static std::optional<state> stateOf(const std::string& path) {
			const std::string contents = hashOf(path);
			const std::optional<struct stat> found = files::status(path);
			if(!found) return std::nullopt;
			return state{S_ISDIR(found->st_mode), found->st_size, found->st_mtim.tv_sec, found->st_mtim.tv_nsec,
				found->st_ino, contents};
		}

		static std::string hashOf(const std::string& path) {
			if(!files::isFile(path) || files::size(path) > HASHED_SIZE) return "";
			return hash::ofFile(path, "md5").value_or("");
		}

		std::string changeText() const {
			const bool isSameOne = after->inode == before->inode;
			if(after->isFolder && isSameOne) return "an entry was added, removed or renamed, or its time was set";
			if(after->size != before->size) {
				return "size " + byteSize::exact(before->size) + " → " + byteSize::exact(after->size);
			}
			if(after->hash != before->hash) return "new contents at the same size";
			if(after->hash.empty() && isSameOne) return "written again at the same size, or touched";
			if(after->hash.empty()) return "replaced by another of the same size";
			return "replaced or touched, size and contents unchanged";
		}
	};

	class listeningPort : public waitCondition {
	public:
		explicit listeningPort(long long port) : port(port) {}

		bool isMet() override {
			return portHolders::anyListening(port, socketTable::TCP);
		}

		std::string metText() const override {
			return portHolders::onPort(port, socketTable::TCP).verdict();
		}

		std::string pendingText() const override {
			return "port " + std::to_string(port) + " still closed; nothing listening";
		}

	private:
		long long port;
	};

	class freedPort : public waitCondition {
	public:
		explicit freedPort(long long port) : port(port) {}

		bool isMet() override {
			return !portHolders::anyListening(port, socketTable::TCP);
		}

		std::string metText() const override {
			return "port " + std::to_string(port) + ": nothing listening";
		}

		std::string pendingText() const override {
			const portHolders holders = portHolders::onPort(port, socketTable::TCP);
			if(!holders.isHeld()) return "port " + std::to_string(port) + " was freed only after the last look";
			return "port " + std::to_string(port) + " still " + holders.holding();
		}

	private:
		long long port;
	};

	class exitingProcess : public waitCondition {
	public:
		explicit exitingProcess(long long pid) : pid(pid), process(procTable::byPid(pid)) {}

		bool isMet() override {
			return !process || !procTable::stillRuns(*process);
		}

		std::string metText() const override {
			if(!process) return "pid " + std::to_string(pid) + " was not running";
			return "pid " + std::to_string(pid) + " exited after running " + ranFor();
		}

		std::string pendingText() const override {
			return "pid " + std::to_string(pid) + " still running, up " + ranFor();
		}

	private:
		long long pid;
		std::optional<runningProcess> process;

		std::string ranFor() const {
			return duration::age(wallClock::now() - process->started) + ": "
				+ utf8Text::clipped(process->command, procTable::CLIP);
		}
	};

	class appearingProcess : public waitCondition {
	public:
		explicit appearingProcess(const std::string& rawPattern) : rawPattern(rawPattern), pattern(rawPattern) {}

		bool isMet() override {
			look();
			return !matches.empty();
		}

		// Whether every command line was tried and none matches.
		bool isCertainlyGone() {
			look();
			return matches.empty() && !tried.hasUnchecked();
		}

		bool hasMatches() const { return !matches.empty(); }

		std::string metText() const override {
			return procTable::counted(matches.size()) + " running: " + procTable::named(matches, SHOWN);
		}

		std::string pendingText() const override {
			return processSubject::noneMatch(rawPattern) + tried.uncheckedClause();
		}

	private:
		static constexpr std::size_t SHOWN = 3;

		std::string rawPattern;
		commandPattern pattern;
		// The pattern as it was tried in the last look.
		commandPattern tried;
		Processes matches;

		void look() {
			tried = pattern;
			matches = procTable::matchingOthers(tried);
		}
	};

	// The opposite of appearingProcess, whose texts it borrows the other way round.
	class vanishingProcess : public waitCondition {
	public:
		explicit vanishingProcess(const std::string& rawPattern) : running(rawPattern) {}

		bool isMet() override {
			return running.isCertainlyGone();
		}

		std::string metText() const override {
			return running.pendingText();
		}

		std::string pendingText() const override {
			if(!running.hasMatches()) return running.pendingText();
			return "still " + running.metText();
		}

	private:
		appearingProcess running;
	};

	// A line matching a pattern written to a file. A file that was replaced, cut or started over is read from the top.
	class appearingLine : public waitCondition {
	public:
		// The scope is what the lines read are called: "line", or "new line" for those past the first bytes.
		appearingLine(const std::string& path, const std::string& rawPattern, const std::string& scope)
			: path(path), rawPattern(rawPattern), pattern(regexTools::delimit(rawPattern)), scope(scope) {}

		void skipWhatIsThere() {
			const std::optional<struct stat> found = files::status(path);
			if(!found) return;
			inode = found->st_ino;
			seenSize = found->st_size;
			unread = seenSize;
			const std::optional<long long> newlines = newlinesIn(path, seenSize);
			isNumbered = newlines.has_value();
			lineNumber = newlines.value_or(0);
			seenEnd = endBefore(seenSize);
		}

		bool isMet() override {
			const std::optional<struct stat> found = files::status(path);
			if(!found) return false;
			readProblem.clear();
			if(isStartedOver(*found)) {
				inode = found->st_ino;
				seenSize = 0;
				unread = 0;
				isNumbered = true;
				lineNumber = 0;
			}
			if(found->st_size == seenSize) return false;
			const bool isFound = readOn();
			seenEnd = endBefore(seenSize);
			return isFound;
		}

		std::string metText() const override {
			std::string place = "a new line";
			if(isNumbered) place = "line " + std::to_string(lineNumber);
			return place + " of " + shownPath::of(path) + ": " + utf8Text::clipped(foundLine, LINE_CLIP);
		}

		std::string pendingText() const override {
			const std::string text = "no " + scope + " matched '" + rawPattern + "' in " + shownPath::of(path);
			const std::string hidden = hiddenPath::because(path);
			if(!hidden.empty()) return text + ", which cannot be looked at: " + hidden;
			if(!files::exists(path)) return text + ", which does not exist";
			if(!files::isReadable(path)) return text + ", which this user may not read";
			if(!readProblem.empty()) return text + ", which cannot be read: " + readProblem;
			const std::string read = quantity::of(linesRead, scope, scope + "s");
			if(linesRead == 0) return text + " (" + read + ")";
			return text + " (" + read + ", the last: " + utf8Text::clipped(lastLine, LINE_CLIP) + ")"
				+ patternLimit::clause(unchecked, scope, scope + "s");
		}

	private:
		static constexpr std::size_t LINE_CLIP = 200;
		// How many of the last bytes read are remembered: a line or two, which a log started over does not repeat in place.
		static constexpr long long REMEMBERED_BYTES = 256;

		std::string path;
		std::string rawPattern;
		std::string pattern;
		std::string scope;
		unsigned long long inode = 0;
		// The file's size when it was last read, the bytes before that, and where the first line not read whole starts.
		long long seenSize = 0;
		std::string seenEnd;
		long long unread = 0;
		// Whether the lines before those read could be counted.
		bool isNumbered = true;
		long long lineNumber = 0;
		long long linesRead = 0;
		// Those of them that PCRE gave up on.
		long long unchecked = 0;
		std::string lastLine;
		std::string foundLine;
		// Why the last look could not read the file to its end, or ''.
		std::string readProblem;

		// Whether what was read is gone: another file has the name, or other bytes stand where it ended.
		bool isStartedOver(const struct stat& found) const {
			if(found.st_ino != inode || found.st_size < seenSize) return true;
			return endBefore(seenSize) != seenEnd;
		}

		// The last bytes of the file up to an offset.
		std::string endBefore(long long offset) const {
			const long long start = std::max(0LL, offset - REMEMBERED_BYTES);
			if(start == offset) return "";
			return files::readPart(path, start, static_cast<std::size_t>(offset - start)).value_or("");
		}

		// Nothing when they cannot be read.
		static std::optional<long long> newlinesIn(const std::string& path, long long length) {
			const std::unique_ptr<byteStream> stream = byteStream::ofFile(path);
			if(!stream) return std::nullopt;
			long long newlines = 0;
			while(length > 0) {
				std::string_view bytes = stream->chunk();
				if(bytes.empty()) break;
				bytes = bytes.substr(0, static_cast<std::size_t>(length));
				newlines += std::count(bytes.begin(), bytes.end(), '\n');
				length -= static_cast<long long>(bytes.size());
			}
			if(!stream->isSound()) return std::nullopt;
			return newlines;
		}

		// An unterminated last line is tried too, so a prompt with no newline still counts, and is read again once more
		// of it has come.
		bool readOn() {
			const std::unique_ptr<byteStream> stream = byteStream::ofFile(path);
			if(!stream || !stream->moveTo(unread)) {
				readProblem = files::lastProblem();
				return false;
			}
			std::string_view line;
			while(stream->nextLine(line)) {
				seenSize = stream->position();
				const bool isWhole = line.ends_with('\n');
				if(isWhole) {
					line.remove_suffix(1);
					unread = seenSize;
					lineNumber++;
					linesRead++;
					lastLine = text::trimRight(line, "\r");
					if(matches(lastLine)) return true;
					if(regex::lastFailed()) unchecked++;
				} else if(matches(std::string(line))) {
					lineNumber++;
					return true;
				}
			}
			if(!stream->isSound()) readProblem = files::lastProblem();
			return false;
		}

		bool matches(const std::string& line) {
			if(!regex::matches(pattern, line)) return false;
			foundLine = line;
			return true;
		}
	};

	class answeringUrl : public waitCondition {
	public:
		answeringUrl(const std::string& given, long long status, double timeout)
			: url(urlText::withScheme(given)), wanted(status), deadline(wallClock::preciseNow() + timeout) {
			static const std::string HTTP_URL = "~^https?://[^/]~i";
			if(!regex::matches(HTTP_URL, url)) fail("--http takes an http:// or https:// URL, not '" + url + "'");
		}

		bool isMet() override {
			httpRequest request;
			request.url = url;
			request.timeout = lookSeconds();
			const httpExchange exchange = httpClient::send(request);
			// The URL has answered with a redirect whatever becomes of the page it leads to.
			const auto awaited = std::find_if(exchange.hops.rbegin(), exchange.hops.rend(),
				[this](const httpResponse& hop) { return isAwaited(hop.status); });
			if(awaited != exchange.hops.rend()) {
				keep(*awaited);
				return true;
			}
			if(exchange.failure.empty()) {
				keep(exchange.hops.back());
			} else {
				lastAnswer = exchange.failure;
			}
			return false;
		}

		std::string metText() const override {
			return url + " answered with " + lastAnswer;
		}

		std::string pendingText() const override {
			std::string awaited = "a 2xx or 3xx status";
			if(wanted > 0) awaited = "status " + std::to_string(wanted);
			return url + " has not answered with " + awaited + "; last: " + lastAnswer;
		}

		std::string artifact() const override {
			return shownArtifact(lastBody);
		}

	private:
		// The most a look gets, so a server that accepts and hangs does not use up the whole wait, and the least, so
		// that one that answers is still seen at the end of the wait.
		static constexpr double LONGEST_LOOK = 5;
		static constexpr double SHORTEST_LOOK = 0.5;

		std::string url;
		long long wanted;
		double deadline;
		std::string lastAnswer = "no answer yet";
		std::string lastBody;

		bool isAwaited(int status) const {
			if(wanted > 0) return status == wanted;
			return status >= 200 && status < 400;
		}

		void keep(const httpResponse& answer) {
			lastAnswer = text::trim("status " + std::to_string(answer.status) + " " + answer.reason);
			lastBody = answer.body;
		}

		// What is left of the wait, to a tenth of a second.
		double lookSeconds() const {
			const double left = std::ceil(10 * (deadline - wallClock::preciseNow())) / 10;
			return std::clamp(left, SHORTEST_LOOK, LONGEST_LOOK);
		}
	};
}

waitCondition::Made waitCondition::pathAppears(const std::string& path) {
	return std::make_unique<appearingPath>(path);
}

waitCondition::Made waitCondition::pathGone(const std::string& path) {
	return std::make_unique<vanishingPath>(path);
}

waitCondition::Made waitCondition::pathChanges(const std::string& path) {
	return std::make_unique<changingPath>(path);
}

waitCondition::Made waitCondition::portListens(long long port) {
	return std::make_unique<listeningPort>(port);
}

waitCondition::Made waitCondition::portFrees(long long port) {
	return std::make_unique<freedPort>(port);
}

waitCondition::Made waitCondition::pidExits(long long pid) {
	if(procTable::processOfThread(pid) != 0) fail("--pid takes a process, and " + processSubject::missing(pid));
	return std::make_unique<exitingProcess>(pid);
}

waitCondition::Made waitCondition::processAppears(const std::string& rawPattern) {
	return std::make_unique<appearingProcess>(rawPattern);
}

waitCondition::Made waitCondition::processGone(const std::string& rawPattern) {
	return std::make_unique<vanishingProcess>(rawPattern);
}

waitCondition::Made waitCondition::lineAddedTo(const std::string& path, const std::string& rawPattern) {
	refuseFolder(path);
	std::unique_ptr<appearingLine> condition = std::make_unique<appearingLine>(path, rawPattern, "new line");
	condition->skipWhatIsThere();
	return condition;
}

waitCondition::Made waitCondition::lineAnywhereIn(const std::string& path, const std::string& rawPattern) {
	refuseFolder(path);
	return std::make_unique<appearingLine>(path, rawPattern, "line");
}

waitCondition::Made waitCondition::httpAnswers(const std::string& url, long long status, double timeout) {
	return std::make_unique<answeringUrl>(url, status, timeout);
}
