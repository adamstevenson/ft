#pragma once
#include <string>

// A new folder for the temporary files of all that a run starts. It goes with this object, whatever is in it then.
class workFolder {
public:
	// Fails when none can be made.
	workFolder();
	~workFolder();
	workFolder(const workFolder&) = delete;
	workFolder& operator=(const workFolder&) = delete;

	const std::string& path() const { return ownPath; }

private:
	std::string ownPath;
};
