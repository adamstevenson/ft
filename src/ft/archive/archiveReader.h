#pragma once
#include "byteStream.h"
#include "text.h"
#include "transferTally.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

struct archiveEntry;
using archiveEntries = std::vector<archiveEntry>;

// One archive member as every reader gives it.
struct archiveEntry {
	// special is a device or a fifo.
	enum class kind { file, folder, link, hardlink, special };

	// Tidied.
	std::string name;
	kind type = kind::file;
	long long size = 0;
	// Permission bits, setuid and the like dropped, a default where the archive records none.
	int mode = 0;
	// With setuid and the like; nothing where the archive records no mode.
	std::optional<int> recordedMode;
	long long mtime = 0;
	// Of a link.
	std::string target;
	// Why the target could not be read, '' when it was.
	std::string targetProblem;
	// A zip's own: the compressed bytes, and "deflate", "stored" ...; '' in a tar.
	long long packed = 0;
	std::string method;
	// No reader gives the content of such an entry.
	bool isEncrypted = false;

	// The mode make() takes for an entry whose archive records none.
	static constexpr long long NO_MODE = -1;

	static archiveEntry make(const std::string& name, kind type, long long size, long long mode, long long mtime,
		const std::string& target);
	// "-rwxr-xr-x 755": the type letter and permissions as tar -tv shows them, then the octal mode.
	std::string modeText() const;
	// A folder ends in /, as tar and unzip list one.
	std::string listedName() const;
	// Of a hard link: the entry it is another name of.
	std::string linkedName() const { return tidy(target); }
	bool holdsBytes() const { return type == kind::file || type == kind::hardlink; }

	static transferTally tally(const archiveEntries& entries);
	// Refuses a name or a link target longer than any that can be extracted.
	void requireReadableNames() const;
	// The name less each . and empty segment and a trailing /, so a path has one spelling. A leading / and any ..
	// stay, for archiveSafety to refuse.
	static std::string tidy(const std::string& name);
};

// What an archive of any kind gives: every entry, then the file entries with their bytes.
class archiveReader {
public:
	// The content is good for the length of the call; content.read(limit) is at most its first limit bytes.
	using visitor = std::function<void(const archiveEntry& entry, byteStream& content)>;
	using indexVisitor = std::function<void(std::size_t index, byteStream& content)>;

	virtual ~archiveReader() = default;
	// In archive order. Refuses the archive for an entry whose names are not readable, as the callers look at each
	// folder above every entry.
	virtual archiveEntries entries() = 0;
	// Visits each file entry, in archive order, whatever the length of its name.
	virtual void eachFile(const visitor& visit) = 0;
	// The same by each file's index in what entries() gave before. Fails when the files are others by now, before it
	// gives the content of one under the name of another.
	void eachFileOf(const archiveEntries& known, const indexVisitor& visit);
};

// A file, folder or link to pack, and the name it gets.
struct archiveMember {
	std::string path;
	std::string name;
	archiveEntry::kind type = archiveEntry::kind::file;
};

// Zip files through libzip (src/full/zipArchive.cpp).
namespace zipArchive {
	std::unique_ptr<archiveReader> reader(const std::string& path);
	void write(const std::string& path, const std::vector<archiveMember>& members);
}
