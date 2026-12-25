#pragma once
#include <cstddef>
#include <utility>
#include <vector>

// The way of a walk down a tree: each folder it is in, with the entries of that folder and how far it is through them.
// They are held in memory, as a walk that called itself for each folder would run out of stack in a deep tree.
//
//   descent<std::string, std::string> way;
//   way.enter(root, namesIn(root));
//   while(way.next()) {
//       const std::string path = way.folder() + "/" + way.entry();
//       if(files::isFolder(path)) way.enter(path, namesIn(path));
//   }
template<class Folder, class Entry>
class descent {
public:
	// Its entries come next, and after them the rest of the folder the walk is in now.
	void enter(Folder folder, std::vector<Entry> entries) {
		levels.push_back({std::move(folder), std::move(entries)});
	}

	// Goes on to the next entry, out of each folder that is through. False when there is none left.
	bool next() {
		while(!levels.empty() && levels.back().reached == levels.back().entries.size()) levels.pop_back();
		if(levels.empty()) return false;
		levels.back().reached++;
		return true;
	}

	// The entry next() went on to, until the walk goes on.
	const Entry& entry() const { return levels.back().entries[levels.back().reached - 1]; }
	// The folder the entry is in, until the walk goes on or enters another.
	const Folder& folder() const { return levels.back().folder; }
	// 1 in the folder entered first.
	long long depth() const { return static_cast<long long>(levels.size()); }

private:
	struct level {
		Folder folder;
		std::vector<Entry> entries;
		std::size_t reached = 0;
	};

	std::vector<level> levels;
};
