#pragma once
#include "archiveReader.h"

#include <memory>
#include <string>

// The kind of archive a path names, read from its suffix.
class archiveKind {
public:
	static constexpr const char* ZIP = "zip";
	// Compressed or not.
	static constexpr const char* TAR = "tar";
	// One compressed file, a.log.xz, read as an archive of one member.
	static constexpr const char* COMPRESSED_FILE = "compressed file";
	static constexpr const char* NAMES = ".zip, .tar, .tar.gz/.tgz, .tar.xz/.txz, .tar.bz2/.tbz2, "
		".tar.zst/.tzst, .tar.lz4, .tar.br, .tar.lzma, .tar.lz, or a bare .gz, .xz, .bz2 ...";

	static std::string of(const std::string& path);
	// '' for a name that is no archive, so a scan can pass it over.
	static std::string recognised(const std::string& path);
	// The compression its name tells, "xz" for a .txz; '' for a .tar or a .zip.
	static std::string compressionOf(const std::string& path);
	static std::unique_ptr<archiveReader> reader(const std::string& path);
	// A reader of the archive at path, of the kind its name has, which a temporary copy does not carry.
	static std::unique_ptr<archiveReader> readerOf(const std::string& path, const std::string& name);
};
