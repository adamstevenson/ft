#include "archiveKind.h"

#include "absentPaths.h"
#include "archiveReaders.h"
#include "compression.h"
#include "fail.h"
#include "files.h"
#include "shownPath.h"

#include <array>

namespace {
	struct shortSuffix {
		const char* suffix;
		const char* compression;
	};

	// One word for .tar and the suffix of a compression.
	constexpr std::array<shortSuffix, 8> SHORT_SUFFIXES = {{{".tgz", "gzip"}, {".txz", "xz"}, {".tbz2", "bzip2"},
		{".tbz", "bzip2"}, {".tb2", "bzip2"}, {".tzst", "zstd"}, {".tlz4", "lz4"}, {".tlz", "lzma"}}};

	std::string shortCompression(const std::string& lowerPath) {
		for(const shortSuffix& known : SHORT_SUFFIXES) {
			if(text::endsWith(lowerPath, known.suffix)) return known.compression;
		}
		return "";
	}
}

std::string archiveKind::of(const std::string& path) {
	const std::string kind = recognised(path);
	if(kind.empty()) fail(shownPath::of(path) + " is not named like an archive: " + NAMES);
	return kind;
}

std::string archiveKind::recognised(const std::string& path) {
	const std::string lower = text::lower(path);
	if(text::endsWith(lower, ".zip")) return ZIP;
	if(text::endsWith(lower, ".tar") || !shortCompression(lower).empty()) return TAR;
	const std::string format = compression::formatNamed(lower);
	if(format.empty()) return "";
	if(text::endsWith(lower, ".tar" + compression::suffixFor(format))) return TAR;
	return COMPRESSED_FILE;
}

std::string archiveKind::compressionOf(const std::string& path) {
	const std::string named = shortCompression(text::lower(path));
	if(!named.empty()) return named;
	return compression::formatNamed(path);
}

std::unique_ptr<archiveReader> archiveKind::reader(const std::string& path) {
	of(path);
	if(!files::isFile(path)) fail(absentPaths::words({path}, "no such archive"));
	return readerOf(path, path);
}

std::unique_ptr<archiveReader> archiveKind::readerOf(const std::string& path, const std::string& name) {
	const std::string kind = of(name);
	if(kind == ZIP) return zipArchive::reader(path);
	if(kind == COMPRESSED_FILE) return compressedFile::reader(path, name);
	return tarArchive::reader(path, name);
}
