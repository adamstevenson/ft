#pragma once
#include "temporaryFile.h"

#include <memory>
#include <string>

// One side of a file comparison: its label, its bytes, and a file holding them for diff to read.
class diffSide {
public:
	static diffSide ofFile(const std::string& path);
	// Text that is not a file (stdin, a version git keeps) goes to a temporary one for diff.
	static diffSide ofText(const std::string& label, const std::string& content);

	const std::string& label() const { return ownLabel; }
	const std::string& content() const { return bytes; }
	const std::string& path() const { return ownPath; }

private:
	std::string ownLabel;
	std::string bytes;
	std::string ownPath;
	std::unique_ptr<temporaryFile> temporary;
};
