#pragma once
#include "ftResult.h"
#include "json.h"
#include "text.h"

#include <deque>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

// The config files (JSON, YAML, INI, .env) this session has read, in the order first read, so a read of another file of
// the same name is compared with them (ft show --shown). Only paths are kept: ft reads both files afresh for each
// comparison, so a file changed since it was shown is compared as it is now.
class shownConfigs {
public:
	// A session reads few config files; past this many the oldest is forgotten.
	static constexpr std::size_t KEPT = 200;

	// Adds the path when it is named as a config file and not yet kept; a file read again keeps its first place.
	void remember(const std::string& path);
	// The files kept that share the path's name, oldest first, the path itself left out.
	Strings sameNamed(const std::string& path) const;
	// The last one kept beside the path whose name is the path's but for its numbers, '' for none.
	std::string otherVersionOf(const std::string& path) const;

private:
	std::deque<std::string> paths;
};

// One read of a call that makes several, and what a refusal calls it: the entry of the call that asked for it, "reads[0]",
// "files[2]" or "file", with the file ("reads[0]: src/b.php") when that entry is a glob of several.
struct labelledRead {
	std::string label;
	Json read;
};

// ft_show: one file, several files, or several reads each with its own range, block, span or map, in one result. One
// object serves the session and may answer several calls at once.
class showTool {
public:
	// The line printed between the reads of one reads=[...] call.
	static constexpr const char* READ_DELIMITER = "----";
	// The options that read part of one file: a range, a block, a span, the end, bytes, hex.
	static const Strings SINGLE_FILE_OPTIONS;
	// Whether a read gives none of them.
	static bool isWholeRead(const Json& read);

	// The tool's parameters as its spec translates them, for a refusal to name.
	explicit showTool(const Json& parameters) : parameters(parameters) {}

	ftResult run(const Json& arguments);

private:
	// What belongs to one call, made for it and handed on.
	struct oneCall {
		// What its paths print relative to.
		std::string shownBase;
		// The files it reads.
		Strings files;
		// The same by the log they could belong to, so a read's note on the rotations of its log leaves out those the same
		// call reads.
		std::unordered_map<std::string, Strings> logs;

		void take(const Strings& paths);
		std::string shownPathOf(const std::string& path) const;
		// The ft_diff call that compares the two.
		std::string diffCall(std::string file, std::string against) const;
		// The notes on files of the call that share a name.
		Strings sameNamedNotes() const;
	};

	Json parameters;
	// Held for each look at the session's state below and each change of it, never while ft runs.
	std::mutex guard;
	shownConfigs configs;
	// The pairs of versions this session has been told how to compare.
	std::set<std::set<std::string>> versionsNoted;
	// Whether this session has been told how to get the content a map leaves out.
	bool isMapNoteGiven = false;

	ftResult readFiles(oneCall& call, const Json& arguments);
	// given are the arguments as they came, before file and files were made one list.
	ftResult readReads(oneCall& call, const Json& arguments, const Json& given);
	ftResult readEach(const oneCall& call, const std::vector<labelledRead>& reads, const Json& arguments,
		const std::string& delimiter);
	ftResult readOne(const oneCall& call, const Json& arguments);
	ftResult mapOf(const oneCall& call, const std::string& path);
	ftResult readPart(const oneCall& call, const Strings& command) const;
	Strings readCommand(const oneCall& call, const Json& arguments, const std::string& path);
	Strings configsNamedLike(const std::string& path);
	// Remembers a settings file as read, with a note on one read earlier in the session whose name differs only in its
	// numbers, said once a pair.
	void noteOtherVersion(const oneCall& call, ftResult& result, const std::string& path);
	// Remembers the file; the one to note beside it, '' for none.
	std::string otherVersionToNote(const oneCall& call, const std::string& path);
};
