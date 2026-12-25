#include "workFolder.h"

#include "fail.h"
#include "files.h"
#include "ownTree.h"
#include "process.h"

#include <cstdlib>

workFolder::workFolder() {
	std::string pattern = files::temporaryFolder() + "/codeloop-XXXXXX";
	if(::mkdtemp(pattern.data()) == nullptr) {
		files::setSystemProblem();
		fail("codeloop: cannot make a folder in " + files::temporaryFolder() + ": " + files::lastProblem());
	}
	// Whole and without symlinks, as the sandbox takes a path.
	ownPath = files::resolved(pattern).value_or(pattern);
}

workFolder::~workFolder() {
	if(ownTree::remove(ownPath)) return;
	console::err("codeloop: " + ownPath + " is still there: " + files::lastProblem() + "\n");
}
