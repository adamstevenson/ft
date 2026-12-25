#include "callAdvisor.h"
#include "files.h"
#include "givenValue.h"
#include "openFiles.h"
#include "pathScope.h"
#include "toolMentions.h"
#include "wallClock.h"

#include <algorithm>

namespace {
	// A writer that last wrote longer ago than this is most likely between two bursts, and a note on it is noise.
	constexpr long long LIVE_SECONDS = 2;
	const Strings READERS = {"ft_show", "ft_tail", "ft_grep"};
	// The descriptors looked through for a file's writer.
	constexpr long long DESCRIPTORS_READ = 50000;

	// Whether some process holds the file open to write it.
	bool hasWriter(const std::string& file) {
		const std::vector<openHandle> handles = openFiles::scan(DESCRIPTORS_READ).on(pathScope::exactly({file}));
		return std::ranges::any_of(handles, [](const openHandle& handle) {
			return text::contains(handle.mode, "append") || text::isOneOf(handle.mode, {"w", "rw"});
		});
	}

	// Every file a read names (file, files, reads).
	Json::List filesNamed(const Json& arguments) {
		Json::List named = givenValue::list(arguments["files"]);
		named.insert(named.begin(), arguments["file"]);
		for(const Json& read : calledWith::readsIn(arguments)) named.push_back(read["file"]);
		return named;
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
			Strings notes;
			for(const std::string& file : filesRead(tool, arguments)) {
				if(written->wroteLast(file) || !files::exists(file)) continue;
				const long long age = std::max(0LL, wallClock::now() - files::modified(file));
				if(age > LIVE_SECONDS || (!hasGrown(file) && !hasWriter(file))) continue;
				notes.push_back(file + " changed " + std::to_string(age) + "s ago and may still be written"
					+ toolMentions::advice("; ft_wait change=" + Json(file).plain() + " waits for its next change"));
			}
			return notes;
		}

		void remember(const std::string& tool, const Json& arguments) override {
			for(const std::string& file : filesRead(tool, arguments)) {
				if(files::exists(file)) sizes[file] = files::size(file);
			}
		}

		bool leads() const override { return true; }

	private:
		callAdvisors::Written written;
		// Each file's size when it was last read.
		std::unordered_map<std::string, long long> sizes;

		bool hasGrown(const std::string& file) const {
			const auto size = sizes.find(file);
			return size != sizes.end() && files::size(file) > size->second;
		}

		// A log read as a pipe step is as much in mid-write as one read alone. A folder searched is no file that grows.
		static Strings filesRead(const std::string& tool, const Json& arguments) {
			Strings read;
			for(const calledWith::call& call : calledWith::calls(tool, arguments)) {
				if(!text::isOneOf(call.tool, READERS)) continue;
				givenValue::append(read, calledWith::resolved(filesNamed(call.arguments), call.arguments));
			}
			std::erase_if(read, files::isFolder);
			return givenValue::distinct(read);
		}
	};
}

callAdvisors::Made callAdvisors::liveFiles(const Written& written) {
	return std::make_unique<::liveFiles>(written);
}
