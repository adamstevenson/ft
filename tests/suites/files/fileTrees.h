#pragma once
#include "files.h"
#include "json.h"
#include "testCase.h"

#include <map>
#include <string>

// Folders of small files, made for a test and looked at afterwards.
namespace fileTrees {
	// Each file's path below the folder and its content; a path that ends in / is an empty folder.
	using tree = std::map<std::string, std::string>;

	// Makes a folder with these in the test's own; its path.
	inline std::string make(testCase& test, const std::string& folder, const tree& contents) {
		test.makeFolder(folder);
		for(const auto& [name, content] : contents) {
			if(text::endsWith(name, "/")) {
				test.makeFolder(folder + "/" + name);
			} else {
				test.write(folder + "/" + name, content);
			}
		}
		return test.pathOf(folder);
	}

	// Of the files alone, as those an empty folder adds nothing to.
	inline tree contentsOf(const std::string& folder) {
		tree contents;
		for(const std::string& name : files::names(folder).value_or(Strings())) {
			const std::string path = folder + "/" + name;
			if(files::isFolder(path) && !files::isLink(path)) {
				for(const auto& [below, content] : contentsOf(path)) contents[name + "/" + below] = content;
			} else {
				contents[name] = files::read(path).value_or("");
			}
		}
		return contents;
	}

	inline Json asJson(const tree& contents) {
		Json shown = Json::object();
		for(const auto& [name, content] : contents) shown[name] = content;
		return shown;
	}

	// "755", with setuid, setgid and the sticky bit before it where one is set.
	inline std::string permissionsOf(const std::string& path) {
		const auto status = files::status(path);
		if(!status) return "";
		return text::format("%o", static_cast<unsigned>(status->st_mode & 07777));
	}
}
