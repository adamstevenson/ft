#pragma once
#include "text.h"

#include <functional>
#include <string>
#include <sys/types.h>

// Holds a process and all it starts to one folder, by the Linux kernel's Landlock and seccomp. docs/SANDBOX.md says
// what that protects from and what not. The way to use it:
//   const int exit = sandbox::supervise([&](const std::string& temporaryFolder) {
//       sandbox::confine({.folder = project}, temporaryFolder);
//       return work();
//   });
namespace sandbox {
	struct walls {
		// The project: read, written and run. It becomes the current folder.
		std::string folder;
		// More folders or files to read and to run, and more to write.
		Strings readable = {};
		Strings writable = {};
		bool hasNetwork = false;
	};

	// Why there can be no sandbox here, in words; '' when there can.
	std::string missing();
	// What this kernel is too old to hold back, a sentence each. They are for the user to read, as the sandbox is made
	// all the same.
	Strings gaps();

	// Whether a folder, given without symlinks, is the whole disk, the user's home folder or one above it. No sandbox
	// is made for such a folder, as it would protect nothing.
	bool holdsHome(const std::string& folder);

	// Confines the calling process, which must have no second thread, and all it starts from here on, for good. It
	// fails with the reason when it cannot, and the process then has to end, as it may be confined in part. It closes
	// every open file but stdin, stdout and stderr, and sets the variables that name the temporary folder and the copy
	// of the user's git settings in it.
	void confine(const walls& walls, const std::string& temporaryFolder);
	// "NAME=value" for those variables, for a program that is started with an environment of its own; none outside.
	Strings variables();

	// Does the work in a copy of this process, with a temporary folder of its own, and returns the exit code the work
	// returned, or 128 plus the signal that ended it. Then every process it left is killed and the folder removed. A
	// signal that asks this process to end is handed on to the copy, which is killed when it does not end soon. In a
	// process that ends with its parent, the end of the parent is such a signal too.
	int supervise(const std::function<int(const std::string& temporaryFolder)>& work);
	// Removes the temporary folder of a supervise() whose process was killed, and so could not do it.
	void removeFolderOf(pid_t supervisor);
}
