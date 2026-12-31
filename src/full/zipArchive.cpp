#include "archiveReader.h"
#include "encoding.h"
#include "fail.h"
#include "files.h"
#include "orderedMap.h"
#include "pathKind.h"
#include "shownPath.h"

#include <climits>
#include <cstring>
#include <zip.h>

namespace {
	using kind = archiveEntry::kind;

	constexpr zip_uint32_t MODE_SHIFT = 16;

	std::string methodName(zip_uint16_t method) {
		// Compression method numbers of the zip format (APPNOTE 4.4.5).
		static const orderedMap<int, std::string> METHODS = {{0, "stored"}, {8, "deflate"}, {9, "deflate64"},
			{12, "bzip2"}, {14, "lzma"}, {93, "zstd"}, {95, "xz"}, {98, "ppmd"}};
		return METHODS.get(method, "method " + std::to_string(method));
	}

	kind kindOf(const std::string& name, mode_t mode) {
		if(text::endsWith(name, "/") || S_ISDIR(mode)) return kind::folder;
		if(S_ISLNK(mode)) return kind::link;
		return kind::file;
	}

	// What an entry says of the system it was made on, and as only that system knows it.
	struct systemAttributes {
		bool isUnix = false;
		// 0 for none.
		mode_t mode = 0;
	};

	struct closeFile {
		void operator()(zip_file_t* file) const { zip_fclose(file); }
	};

	// An entry's content. Read by index, because two entries of a zip may have the same name.
	class zipContent : public byteStream {
	public:
		zipContent(zip_t* zip, zip_uint64_t index) : file(zip_fopen_index(zip, index, 0)) {}

		bool isOpen() const { return file != nullptr; }

	protected:
		long long fill(char* into, std::size_t size) override {
			const zip_int64_t received = zip_fread(file.get(), into, size);
			if(received < 0) files::setProblem(zip_file_strerror(file.get()));
			return received;
		}

	private:
		std::unique_ptr<zip_file_t, closeFile> file;
	};

	struct discardZip {
		void operator()(zip_t* zip) const { zip_discard(zip); }
	};

	class zipReader : public archiveReader {
	public:
		explicit zipReader(const std::string& path) {
			int problem = 0;
			zip.reset(zip_open(path.c_str(), ZIP_RDONLY, &problem));
			if(zip) return;
			fail(shownPath::of(path) + " is not a zip archive, or it is damaged (zip error "
				+ std::to_string(problem) + ")");
		}

		archiveEntries entries() override {
			archiveEntries found;
			for(zip_uint64_t index = 0; index < size(); index++) {
				found.push_back(entryAt(index));
				found.back().requireReadableNames();
			}
			return found;
		}

		void eachFile(const visitor& visit) override {
			for(zip_uint64_t index = 0; index < size(); index++) {
				const archiveEntry entry = entryAt(index);
				if(entry.type != kind::file) continue;
				zipContent content(zip.get(), index);
				const std::string shown = shownPath::onOneLine(entry.name) + " in the zip";
				if(!content.isOpen()) fail("cannot read " + shown + ": " + zip_strerror(zip.get()));
				visit(entry, content);
				if(!content.isSound()) fail(shown + " does not decompress: " + files::lastProblem());
			}
		}

	private:
		std::unique_ptr<zip_t, discardZip> zip;

		zip_uint64_t size() const { return static_cast<zip_uint64_t>(zip_get_num_entries(zip.get(), 0)); }

		// The unix mode travels in the high half of the external attributes, as zip -X and unzip keep it.
		systemAttributes attributesAt(zip_uint64_t index) const {
			zip_uint8_t system = 0;
			zip_uint32_t attributes = 0;
			if(zip_file_get_external_attributes(zip.get(), index, 0, &system, &attributes) != 0) {
				fail("cannot read the mode of entry " + std::to_string(index + 1) + " of the zip: "
					+ zip_strerror(zip.get()));
			}
			if(system != ZIP_OPSYS_UNIX) return {};
			return {true, attributes >> MODE_SHIFT};
		}

		// A name from unix has the bytes the file had. In one of another system that does not say it is UTF-8, libzip
		// reads code page 437, as DOS wrote it.
		std::string nameAt(zip_uint64_t index, bool isUnix) const {
			zip_flags_t reading = ZIP_FL_ENC_GUESS;
			if(isUnix) reading = ZIP_FL_ENC_RAW;
			const char* name = zip_get_name(zip.get(), index, reading);
			if(name == nullptr) {
				fail("cannot read the name of entry " + std::to_string(index + 1) + " of the zip: "
					+ zip_strerror(zip.get()));
			}
			return name;
		}

		// Where the link leads, or why that cannot be read, so that a list can still show the zip. No more is read than
		// the longest path takes, as a small zip may hold gigabytes in its place.
		void readTarget(zip_uint64_t index, archiveEntry& link) const {
			zipContent content(zip.get(), index);
			if(!content.isOpen()) {
				link.targetProblem = zip_strerror(zip.get());
				return;
			}
			const std::string target = content.read(PATH_MAX);
			if(!content.isSound()) {
				link.targetProblem = files::lastProblem();
				return;
			}
			if(target.size() == PATH_MAX) {
				fail(link.name
					+ " in the zip is a link to a path longer than any can be; the zip is damaged or made to do harm");
			}
			link.target = target;
		}

		archiveEntry entryAt(zip_uint64_t index) const {
			zip_stat_t status;
			zip_stat_init(&status);
			if(zip_stat_index(zip.get(), index, 0, &status) != 0) {
				fail("cannot read entry " + std::to_string(index + 1) + " of the zip: " + zip_strerror(zip.get()));
			}
			const auto [isUnix, mode] = attributesAt(index);
			const std::string name = nameAt(index, isUnix);
			const kind type = kindOf(name, mode);
			long long recordedMode = archiveEntry::NO_MODE;
			if(mode != 0) recordedMode = mode;
			archiveEntry entry = archiveEntry::make(name, type, static_cast<long long>(status.size), recordedMode,
				status.mtime, "");
			if(type == kind::link) readTarget(index, entry);
			entry.packed = static_cast<long long>(status.comp_size);
			entry.method = methodName(status.comp_method);
			entry.isEncrypted = status.encryption_method != ZIP_EM_NONE;
			if(entry.isEncrypted) entry.method += ", encrypted";
			return entry;
		}
	};

	// What a link's entry holds, null for a failure. Content is read when the zip is closed, so it is a copy that libzip
	// frees.
	zip_source_t* linkSource(zip_t* zip, const std::string& path) {
		const std::optional<std::string> target = files::linkTarget(path);
		if(!target) fail("cannot read the link " + shownPath::of(path) + ": " + files::lastProblem());
		char* copy = ::strdup(target->c_str());
		if(copy == nullptr) fail("no memory for the link " + shownPath::of(path));
		return zip_source_buffer(zip, copy, target->size(), 1);
	}

	// Where the entry got placed, below 0 for a failure.
	zip_int64_t placeOf(zip_t* zip, const archiveMember& member) {
		if(member.type == kind::folder) return zip_dir_add(zip, member.name.c_str(), 0);
		zip_source_t* source = nullptr;
		if(member.type == kind::link) {
			source = linkSource(zip, member.path);
		} else {
			source = zip_source_file(zip, member.path.c_str(), 0, ZIP_LENGTH_TO_END);
		}
		if(source == nullptr) return -1;
		const zip_int64_t place = zip_file_add(zip, member.name.c_str(), source, 0);
		if(place < 0) zip_source_free(source);
		return place;
	}

	// Opening a named pipe to read it waits for a writer that may never come.
	void requireStorable(const std::string& path, const struct stat& status) {
		if(pathKind::isFile(status) || pathKind::isFolder(status) || pathKind::isLink(status)) return;
		fail("cannot pack " + shownPath::of(path) + ": it is a " + pathKind::word(status)
			+ ", and a zip holds only files, folders and links; a .tar.gz takes it");
	}

	// A zip has no way to say what the bytes of such a name are, so every program guesses another one.
	void requireStorableName(const archiveMember& member) {
		if(encoding::isUtf8(member.name)) return;
		fail("cannot pack " + shownPath::of(member.path) + ": its name is not UTF-8, and a zip would not keep it;"
			" a .tar.gz takes it");
	}

	// libzip reads the files when the zip is closed, and does not say which one it could not read.
	void requireReadable(const std::vector<archiveMember>& members) {
		for(const archiveMember& member : members) {
			if(member.type != kind::file || files::isReadable(member.path)) continue;
			files::setSystemProblem();
			fail("cannot read " + shownPath::of(member.path) + ": " + files::lastProblem());
		}
	}

	// Each entry carries its unix mode, file type bits included, where unzip and zipReader look for it, and its time,
	// which libzip takes over from files alone.
	bool add(zip_t* zip, const archiveMember& member) {
		const std::optional<struct stat> status = files::linkStatus(member.path);
		if(!status) fail("cannot pack " + shownPath::of(member.path) + ": " + files::lastProblem());
		requireStorable(member.path, *status);
		requireStorableName(member);
		const zip_int64_t place = placeOf(zip, member);
		if(place < 0) return false;
		const auto index = static_cast<zip_uint64_t>(place);
		const zip_uint32_t attributes = static_cast<zip_uint32_t>(status->st_mode) << MODE_SHIFT;
		return zip_file_set_external_attributes(zip, index, 0, ZIP_OPSYS_UNIX, attributes) == 0
			&& zip_file_set_mtime(zip, index, status->st_mtime, 0) == 0;
	}
}

std::unique_ptr<archiveReader> zipArchive::reader(const std::string& path) {
	return std::make_unique<zipReader>(path);
}

void zipArchive::write(const std::string& path, const std::vector<archiveMember>& members) {
	requireReadable(members);
	int problem = 0;
	std::unique_ptr<zip_t, discardZip> zip(zip_open(path.c_str(), ZIP_CREATE | ZIP_TRUNCATE, &problem));
	if(!zip) fail("cannot create the zip (zip error " + std::to_string(problem) + ")");
	for(const archiveMember& member : members) {
		if(!add(zip.get(), member)) fail("cannot pack " + shownPath::of(member.path) + ": " + zip_strerror(zip.get()));
	}
	if(zip_close(zip.get()) != 0) fail(std::string("cannot write the zip: ") + zip_strerror(zip.get()));
	// Closing freed it.
	(void)zip.release();
}
