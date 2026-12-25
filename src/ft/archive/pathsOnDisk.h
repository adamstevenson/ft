#pragma once
#include "folderTrail.h"

#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

// What is on disk now where the entries of an archive would go. The system is asked for each folder above them once,
// and for nothing below a folder that is missing.
class pathsOnDisk {
public:
	enum class kind { missing, folder, link, other };

	// Below this folder, which may be missing itself.
	explicit pathsOnDisk(const std::string& top);

	// The first folder above the name that is a link, or ''.
	std::string linkAbove(const std::string& name) { return firstAbove(name, {kind::link}); }
	// The first that is there and no folder, or ''.
	std::string otherThanFolderAbove(const std::string& name) { return firstAbove(name, {kind::link, kind::other}); }
	kind kindOf(const std::string& name);

	class trail : public folderTrail {
	public:
		explicit trail(pathsOnDisk& paths) : paths(paths) {}
		void enter(const std::string& folder) override;
		void leave() override;
		bool isAtLink() const override { return isAt(kind::link); }
		const std::string& path() const override { return ownPath; }
		bool isAt(kind wanted) const;

	private:
		pathsOnDisk& paths;
		// The number of each folder it is in.
		std::vector<std::size_t> way = {TOP};
		std::string ownPath;
	};

private:
	static constexpr std::size_t TOP = 0;

	std::string top;
	// Of each path met, by its number.
	std::vector<kind> kinds;
	// The number of the folder a path is in, a slash and its name => its own number.
	std::unordered_map<std::string, std::size_t> numbers;

	std::string firstAbove(const std::string& name, const std::vector<kind>& wanted);
	std::size_t numberOf(std::size_t folder, const std::string& name, const std::string& path);
	kind asked(const std::string& name) const;
};
