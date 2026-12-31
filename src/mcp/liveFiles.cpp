#include "callAdvisor.h"
#include "files.h"
#include "givenValue.h"
#include "openFiles.h"
#include "pathGlob.h"
#include "pathScope.h"
#include "toolMentions.h"
#include "wallClock.h"

#include <algorithm>
#include <optional>
#include <unordered_set>
#include <utility>

namespace {
	// A writer that last wrote longer ago than this is most likely between two bursts, and a note on it is noise.
	constexpr long long LIVE_SECONDS = 2;
	const Strings READERS = {"ft_show", "ft_tail", "ft_grep"};
	// The descriptors looked through for a file's writer.
	constexpr long long DESCRIPTORS_READ = 50000;

	// Who holds the files of one call open. The processes are looked through once, when the first file asks for it.
	class writerLookup {
	public:
		// Whether some process holds the file open to write it.
		bool hasWriter(const std::string& file) {
			if(!open) open = openFiles::scan(DESCRIPTORS_READ);
			return std::ranges::any_of(open->on(pathScope::exactly({file})), [](const openHandle& handle) {
				return text::contains(handle.mode, "append") || text::isOneOf(handle.mode, {"w", "rw"});
			});
		}

	private:
		std::optional<openFiles> open;
	};

	// Every path a read names (file, files, reads), each of reads under a base of its own when it has one.
	Strings pathsNamed(const Json& arguments) {
		Json::List named = givenValue::list(arguments["files"]);
		named.insert(named.begin(), arguments["file"]);
		Strings paths = calledWith::resolved(named, arguments);
		for(Json read : calledWith::readsIn(arguments)) {
			if(!read.isObject()) continue;
			givenValue::lendBase(read, arguments);
			givenValue::append(paths, calledWith::resolved({std::as_const(read)["file"]}, read));
		}
		return paths;
	}

	// The files a glob matches, or the path itself when it is none or something has that very name.
	Strings filesAt(const std::string& path) {
		if(!pathGlob::isPattern(path) || files::exists(path)) return {path};
		return pathGlob::expand(path);
	}

	// One key for a file, however a call spells its path.
	std::string keyOf(const std::string& file) {
		return files::resolved(file).value_or(file);
	}

	// A log a server appends to, a report a job has not finished: a read of it says how long ago it changed, so its
	// last lines are not taken for the whole story. A recent change alone is no sign of a writer: a file just made
	// whole has one too. The file must have grown since the session read it, or be open for writing. A file ft itself
	// wrote last has no other writer. Measured: told of every file changed a second ago, models waited for a task file
	// to change.
	class liveFiles : public callAdvisor {
	public:
		explicit liveFiles(const callAdvisors::Written& written) : written(written) {}

		Strings notesFor(const std::string& tool, const Json& arguments) override {
			filesOfCall = filesRead(tool, arguments);
			Strings notes;
			writerLookup writers;
			std::unordered_set<std::string> seen;
			for(const std::string& file : filesOfCall) {
				if(!files::exists(file)) continue;
				const long long age = std::max(0LL, wallClock::now() - files::modified(file));
				if(age > LIVE_SECONDS || !seen.insert(keyOf(file)).second || written->wroteLast(file)) continue;
				if(!hasGrown(file) && !writers.hasWriter(file)) continue;
				notes.push_back(file + " changed " + std::to_string(age) + "s ago and may still be written"
					+ toolMentions::advice("; ft_wait change=" + Json(file).plain() + " waits for its next change"));
			}
			return notes;
		}

		void remember(const std::string&, const Json&) override {
			for(const std::string& file : filesOfCall) {
				if(files::exists(file)) sizes[keyOf(file)] = files::size(file);
			}
			filesOfCall.clear();
		}

		bool leads() const override { return true; }

	private:
		callAdvisors::Written written;
		// Each file's size when it was last read, by its resolved path.
		std::unordered_map<std::string, long long> sizes;
		// What the call under way read, from its notes until it is remembered: no other call comes in between, and a glob
		// over a large tree is walked once.
		Strings filesOfCall;

		bool hasGrown(const std::string& file) const {
			const auto size = sizes.find(keyOf(file));
			return size != sizes.end() && files::size(file) > size->second;
		}

		// A log read as a pipe step is as much in mid-write as one read alone. A folder searched is no file that grows.
		static Strings filesRead(const std::string& tool, const Json& arguments) {
			Strings read;
			for(const calledWith::call& call : calledWith::calls(tool, arguments)) {
				if(!text::isOneOf(call.tool, READERS)) continue;
				for(const std::string& path : pathsNamed(call.arguments)) givenValue::append(read, filesAt(path));
			}
			std::erase_if(read, files::isFolder);
			return givenValue::distinct(read);
		}
	};
}

callAdvisors::Made callAdvisors::liveFiles(const Written& written) {
	return std::make_unique<::liveFiles>(written);
}
