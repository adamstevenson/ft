#pragma once
#include "byteStream.h"

#include <memory>
#include <string>

// A file's text (decodedFile) for a count that reads it once from end to end: a compressed file is decompressed as it
// is read, so a log of any size takes the same memory.
class decodedStream {
public:
	static std::unique_ptr<byteStream> open(const std::string& path);
	// The size of a file large enough to be read in stretches (fileStretch) whose text is its bytes; 0 for any other.
	static long long sizeInStretches(const std::string& path);
	// Refuses a file whose reading stopped before its end, as that of a damaged compressed file does.
	static void requireWhole(const byteStream& stream, const std::string& path);
};
