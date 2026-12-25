#pragma once
#include "process.h"
#include "text.h"

#include <string>

// A repository of a test's own, spoken to with the git program.
class gitRepository {
public:
	// Makes the folder and a repository in it, whose first branch is main.
	explicit gitRepository(const std::string& folder) : folder(folder) {
		process::run({.command = {"git", "init", "-q", "-b", "main", folder}});
	}

	// What git printed, its errors too, without the line end.
	std::string git(const Strings& arguments) const {
		Strings command = {"git", "-C", folder, "-c", "user.email=t@example.test", "-c", "user.name=t", "-c",
			"protocol.file.allow=always"};
		command.insert(command.end(), arguments.begin(), arguments.end());
		return text::trim(process::run({.command = command, .mergesErrors = true}).output);
	}

	void commit(const std::string& message) const {
		git({"commit", "-q", "-am", message});
	}

private:
	std::string folder;
};
