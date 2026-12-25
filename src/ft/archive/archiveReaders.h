#pragma once
#include "archiveReader.h"

#include <memory>
#include <string>

// In both, name is what the file goes by, which a temporary copy of a nested one does not carry.

// A tar, plain or in any of the compression formats.
namespace tarArchive {
	std::unique_ptr<archiveReader> reader(const std::string& path, const std::string& name);
}

// One compressed file as an archive of one member: the file it compresses, by its own name less .xz or the like. A gzip
// file may store another name and an mtime in its header, which count as gzip -dN counts them.
namespace compressedFile {
	std::unique_ptr<archiveReader> reader(const std::string& path, const std::string& name);
}
