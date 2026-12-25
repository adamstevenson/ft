#pragma once
#include "byteStream.h"
#include "fileVersion.h"
#include "replacementFile.h"

#include <optional>
#include <string>
#include <string_view>

// Puts a file's new content in its place in one step. The content waits in memory up to a limit and in a temporary
// file beside the target past it, so an edit that comes to nothing seldom writes at all. A writer that goes away
// without commit() leaves the file as it was and no temporary file behind. It is to be made before the target is read, as
// it refuses to replace one that was changed since.
class streamWriter {
public:
	streamWriter(const std::string& targetPath, const std::string& dominantTerminator);
	// Puts these bytes in the place of the file's own; commit().
	static std::string rewrite(const std::string& path, std::string_view bytes);
	// The same, refused when the file is no longer the version the bytes were made from.
	static std::string rewrite(const std::string& path, std::string_view bytes, const fileVersion& read);

	// A line's ending waits for the next line, so the last one can follow the file's own trailing-newline style at
	// finish(). '' stands for the file's line ending.
	void writeLine(std::string_view content, std::string_view terminator);
	void writeRaw(std::string_view bytes);
	// The first bytes of the target, as they are.
	void keepStart(long long length);
	// The rest of a stream as it is. When the stream is already at its end the last line's ending still waits.
	void absorbStream(byteStream& source);

	void finish(bool hadTrailingTerminator);
	// Puts all of the content in the temporary file: its path.
	const std::string& settle();

	struct placing {
		// Why the file is still as it was; '' when the content is in its place.
		std::string problem;
		// What that changed beside the content, for a note: replacedFile::changeNote().
		std::string note;
	};

	placing place();
	// place(), refused when it fails: the note.
	std::string commit();
	void discard();

private:
	streamWriter(const std::string& targetPath, const std::string& dominantTerminator, const fileVersion& read);
	void writeWaitingTerminator();
	void store(std::string_view bytes);

	std::string targetPath;
	std::string dominant;
	fileVersion original;
	// Made once there is something to put in it.
	std::optional<replacementFile> replacement;
	std::string held;
	std::string waitingTerminator;
};
