#include "standingEntries.h"

using kind = archiveEntry::kind;

standingEntries::standingEntries(const archiveEntries& entries) : replaced(entries.size()), contents(entries.size()) {
	std::unordered_map<std::string, std::size_t> lastOf;
	for(std::size_t index = 0; index < entries.size(); index++) {
		const archiveEntry& entry = entries[index];
		if(entry.type == kind::file) contents[index] = index;
		if(entry.type == kind::hardlink) {
			const auto linked = lastOf.find(entry.linkedName());
			if(linked != lastOf.end()) contents[index] = contents[linked->second];
		}
		const auto [earlier, isFirst] = lastOf.try_emplace(entry.name, index);
		if(isFirst) continue;
		replaced[earlier->second] = true;
		earlier->second = index;
	}
	findLaterContents(entries, lastOf);
}

// Of the hard links packed before the file they name, which tar never writes but an archive may hold.
void standingEntries::findLaterContents(const archiveEntries& entries,
		const std::unordered_map<std::string, std::size_t>& lastOf) {
	for(std::size_t index = 0; index < entries.size(); index++) {
		if(entries[index].type != kind::hardlink || contents[index]) continue;
		const auto linked = lastOf.find(entries[index].linkedName());
		if(linked != lastOf.end() && entries[linked->second].type == kind::file) contents[index] = linked->second;
	}
}
