#pragma once
#include "ftResult.h"
#include "json.h"
#include "text.h"

#include <deque>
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

// ft_show: one file, several files, or several reads each with its own range, block, span or map, in one result.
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
	Json parameters;
	shownConfigs configs;
	// The pairs of versions this session has been told how to compare.
	std::set<std::set<std::string>> versionsNoted;
	// Whether this session has been told how to get the content a map leaves out.
	bool isMapNoteGiven = false;
	// What the paths of the call being answered print relative to.
	std::string shownBase;
	// The files of the call being answered.
	Strings callFiles;
	// The same by the log they could belong to, so a read's note on the rotations of its log leaves out those the same
	// call reads.
	std::unordered_map<std::string, Strings> callLogs;

	void takeCallFiles(const Strings& paths);
	ftResult readFiles(const Json& arguments);
	ftResult readReads(const Json& arguments);
	ftResult readEach(const std::string& list, const Json::List& reads, const Json& arguments,
		const std::string& delimiter);
	ftResult readOne(const Json& arguments);
	ftResult mapOf(const std::string& path);
	ftResult readPart(const Strings& command) const;
	Strings readCommand(const Json& arguments, const std::string& path) const;
	// The notes on files the call read that share a name.
	Strings sameNamedNotes() const;
	// The note on a settings file read earlier in the session whose name differs only in its numbers, said once a pair.
	void noteOtherVersion(ftResult& result, const std::string& path);
	std::string diffCall(std::string file, std::string against) const;
	std::string shownPathOf(const std::string& path) const;
};
