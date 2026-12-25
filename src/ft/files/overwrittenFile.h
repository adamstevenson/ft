#pragma once
#include <string>
#include <string_view>

// A file whose content is written over in place, where no other file can take its place: in a folder closed to the
// user, or mounted by itself.
class overwrittenFile {
public:
	enum class outcome {
		WRITTEN,
		// It holds what it did before.
		KEPT,
		// It holds part of the new content.
		BROKEN
	};

	// The room for all of the content is made before the first byte is written, so that a full disk costs nothing. The
	// reason for a failure is in files::lastProblem().
	static outcome write(const std::string& path, std::string_view bytes);
};
