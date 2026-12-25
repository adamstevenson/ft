#pragma once
#include "text.h"

#include <optional>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <vector>

// The file system. A call that fails answers false or nothing and leaves the reason in lastProblem().
namespace files {
	// Why the last call that failed did, in the system's words: "Permission denied", "No such file or directory".
	const std::string& lastProblem();
	void setProblem(const std::string& reason);
	// The same from errno.
	void setSystemProblem();

	// These follow a symlink; a broken one does not exist.
	bool exists(const std::string& path);
	bool isFile(const std::string& path);
	bool isFolder(const std::string& path);
	bool isLink(const std::string& path);
	bool isReadable(const std::string& path);
	bool isWritable(const std::string& path);
	bool isExecutable(const std::string& path);
	// 0 when the path has none.
	long long size(const std::string& path);
	long long modified(const std::string& path);
	std::optional<struct stat> status(const std::string& path);
	std::optional<struct stat> linkStatus(const std::string& path);

	// "a/b" for "a/b/c", "." for "c", "/" for "/c".
	std::string folderOf(std::string_view path);
	std::string nameOf(std::string_view path);
	// Whether the path lies in the folder at any depth, by their names alone: both absolute, or both from one place.
	bool isInside(std::string_view path, std::string_view folder);
	// The same, or the path is the folder itself.
	bool isAtOrInside(std::string_view path, std::string_view folder);
	// The path as written from the folder it is inside; '' when it is not inside it.
	std::string below(std::string_view folder, std::string_view path);
	// The name less its extension, and the extension without its dot.
	std::string stemOf(std::string_view path);
	std::string extensionOf(std::string_view path);
	// The absolute path with every symlink followed; nothing when it does not exist.
	std::optional<std::string> resolved(const std::string& path);
	std::optional<std::string> linkTarget(const std::string& path);
	std::string currentFolder();
	// TMPDIR, else /tmp.
	std::string temporaryFolder();

	std::optional<std::string> read(const std::string& path);
	std::optional<std::string> readPart(const std::string& path, long long offset, std::size_t length);
	// What is left to read on a descriptor that is open already.
	std::optional<std::string> readOpened(int descriptor);
	bool write(const std::string& path, std::string_view bytes);
	bool append(const std::string& path, std::string_view bytes);
	bool copy(const std::string& from, const std::string& to);
	// The same into a file that is not there yet, which nobody can read who cannot read the first one.
	bool copyToNew(const std::string& from, const std::string& to);

	struct entry {
		std::string name;
		// The S_IFMT bits of its mode, 0 on a filesystem whose listing does not tell them.
		mode_t kindBits;
	};

	// What a folder holds in byte order, without . and ..
	std::optional<std::vector<entry>> entries(const std::string& folder);
	std::optional<Strings> names(const std::string& folder);
	// Paths a shell glob matches, in byte order. As in bash no wildcard stands for . or .., and a glob that ends in /
	// is one for folders, which are named without it.
	Strings matching(const std::string& glob);
	// The same, adding to closed each folder that this user may not look into where the glob had to.
	Strings matching(const std::string& glob, Strings& closed);

	bool makeFolder(const std::string& path, mode_t mode = 0777, bool withParents = false);
	bool removeFile(const std::string& path);
	bool removeFolder(const std::string& path);
	bool rename(const std::string& from, const std::string& to);
	bool makeLink(const std::string& target, const std::string& link);
	bool setMode(const std::string& path, mode_t mode);
	bool setTimes(const std::string& path, long long modified);
	// A new empty file only its owner can read, named prefix plus six characters; '' when none can be made.
	std::string newTemporary(const std::string& folder, const std::string& prefix);
}
