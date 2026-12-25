#pragma once
#include "folderTrail.h"

#include <cstdint>
#include <string>
#include <unordered_set>
#include <vector>

// Names in an archive, asked for the folders above another name. A hash that grows along that name rules out nearly
// every folder of it, so a path of thousands of folders is read once and not once for each of them.
class nameSet {
public:
	void insert(const std::string& name);
	void erase(const std::string& name) { names.erase(name); }
	bool contains(const std::string& name) const { return names.contains(name); }
	// The first folder above a relative name that is in the set, or ''.
	std::string firstAbove(const std::string& name) const;

	// For a set of links.
	class trail : public folderTrail {
	public:
		explicit trail(const nameSet& links);
		void enter(const std::string& folder) override;
		void leave() override;
		bool isAtLink() const override;
		const std::string& path() const override { return ownPath; }

	private:
		const nameSet& links;
		// Of each folder it is in.
		std::vector<std::uint64_t> hashesOfWay;
		std::string ownPath;
	};

private:
	std::unordered_set<std::string> names;
	// Of every name that was ever in it.
	std::unordered_set<std::uint64_t> hashes;
};
