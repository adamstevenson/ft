#pragma once
#include "hookCall.h"
#include "orderedMap.h"

#include <string>
#include <vector>

// What a call of ft_batch or ft_write did to each file, those it was refused left out. ft_write names one file and its
// content. ft_batch is given a map of file paths, each with its ops or with one alone, as its arguments or as the value
// of one of them, or a list under "edits" of ops that each name their file; any of these may also come as JSON text.
// Every path is placed as hookCall::placed() says.
class editPayload {
public:
	struct fileEdit {
		// The texts it put in, a line each, and those it took out or replaced.
		std::string written;
		std::string removed;
		// How many lines it changed. A delete writes nothing, and counts as one.
		long long lines = 0;
	};

	explicit editPayload(const hookCall& call);

	// By path, in the order of the call.
	const orderedMap<std::string, fileEdit>& files() const { return edits; }
	bool touchesCode() const;

private:
	orderedMap<std::string, fileEdit> edits;

	void addMap(const hookCall& call, const Json& map);
	void addFlatList(const hookCall& call, const Json& ops);
	void addOps(const std::string& path, const Json& ops);
};
