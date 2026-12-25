#include "archiveReaders.h"

#include "compression.h"
#include "decodedFile.h"
#include "fail.h"
#include "files.h"
#include "shownPath.h"

#include <algorithm>
#include <optional>

namespace {
	// The header of a gzip file, RFC 1952.
	constexpr std::size_t FLAGS_AT = 3;
	constexpr std::size_t MODIFIED_AT = 4;
	constexpr std::size_t HEADER_BYTES = 10;
	constexpr unsigned EXTRA_FLAG = 0x04;
	constexpr unsigned NAME_FLAG = 0x08;
	// More than any header with a name in it takes.
	constexpr std::size_t HEAD_BYTES = 4096;

	class compressedFileReader : public archiveReader {
	public:
		compressedFileReader(const std::string& path, const std::string& name, const std::string& format)
			: path(path), name(name), format(format) {}

		archiveEntries entries() override { return {entry()}; }

		void eachFile(const visitor& visit) override {
			const archiveEntry only = entry();
			visit(only, *opened());
		}

	private:
		std::string path;
		std::string name;
		std::string format;
		std::optional<long long> unpackedSize;

		std::unique_ptr<byteStream> opened() const {
			std::unique_ptr<byteStream> stream = compression::openedFile(path, format);
			if(!stream) fail("cannot read " + shownPath::of(path) + ": " + files::lastProblem());
			return stream;
		}

		// Counted by reading the content through, since few formats store it and what gzip stores wraps at 4GB.
		long long countedSize() const {
			const std::unique_ptr<byteStream> stream = opened();
			while(!stream->chunk().empty()) continue;
			if(!stream->isSound()) fail(shownPath::of(name) + " does not decompress: " + files::lastProblem());
			return stream->position();
		}

		archiveEntry entry() {
			if(!unpackedSize) unpackedSize = countedSize();
			std::string head;
			if(format == "gzip") head = files::readPart(path, 0, HEAD_BYTES).value_or("");
			long long modified = numberAt(head, MODIFIED_AT, 4);
			if(modified == 0) modified = files::modified(path);
			std::string member = storedName(head);
			if(member.empty()) member = ownName();
			return archiveEntry::make(member, archiveEntry::kind::file, *unpackedSize, archiveEntry::NO_MODE, modified,
				"");
		}

		std::string ownName() const {
			if(compression::formatNamed(name).empty()) return files::nameOf(name);
			return files::stemOf(name);
		}

		// Of a gzip file whose header has one, else ''.
		static std::string storedName(const std::string& head) {
			const long long flags = numberAt(head, FLAGS_AT, 1);
			if((flags & NAME_FLAG) == 0) return "";
			std::size_t start = HEADER_BYTES;
			if((flags & EXTRA_FLAG) != 0) start += 2 + static_cast<std::size_t>(numberAt(head, HEADER_BYTES, 2));
			const std::size_t end = head.find('\0', start);
			if(end == text::npos) return "";
			return files::nameOf(std::string_view(head).substr(start, end - start));
		}

		// Little-endian; bytes past the end count as 0.
		static long long numberAt(const std::string& head, std::size_t offset, std::size_t length) {
			long long number = 0;
			for(std::size_t at = std::min(head.size(), offset + length); at > offset; at--) {
				number = number * 256 + static_cast<unsigned char>(head[at - 1]);
			}
			return number;
		}
	};
}

std::unique_ptr<archiveReader> compressedFile::reader(const std::string& path, const std::string& name) {
	const std::string format = decodedFile::compressionIn(name, decodedFile::headOf(path));
	if(format.empty()) {
		const std::string named = compression::formatNamed(name);
		fail(shownPath::of(name) + " is named " + compression::suffixFor(named) + " but is not " + named
			+ "-compressed");
	}
	return std::make_unique<compressedFileReader>(path, name, format);
}
