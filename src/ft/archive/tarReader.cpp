#include "archiveReaders.h"

#include "compression.h"
#include "decodedFile.h"
#include "fail.h"
#include "files.h"
#include "shownPath.h"

#include <algorithm>
#include <charconv>
#include <limits>
#include <numeric>
#include <optional>
#include <unordered_map>

namespace {
	constexpr std::size_t BLOCK = 512;
	// What reading past content takes at a time; a plain tar's longer content is jumped over.
	constexpr long long SKIPPED_AT_ONCE = 64 * 1024;
	// Metadata members (long names, pax headers) are small by nature.
	constexpr long long METADATA_LIMIT = 1048576;

	// A tar's bytes, decompressed by what its first bytes say it is.
	class tarStream {
	public:
		tarStream(const std::string& path, const std::string& name) : path(path) {
			const std::string format = decodedFile::compressionIn(name, decodedFile::headOf(path));
			isPlain = format.empty();
			if(isPlain) {
				stream = byteStream::ofFile(path);
			} else {
				stream = compression::openedFile(path, format);
			}
			if(!stream) fail("cannot read " + shown() + ": " + files::lastProblem());
		}

		std::string shown() const { return shownPath::of(path); }

		// Fewer bytes only where the content ends.
		std::string read(std::size_t length) { return stream->read(length); }

		// False when the content ends first.
		bool skip(long long length) {
			if(isPlain && length > SKIPPED_AT_ONCE) {
				const long long position = stream->position();
				return length <= files::size(path) - position && stream->moveTo(position + length);
			}
			while(length > 0) {
				const std::size_t skipped = read(static_cast<std::size_t>(std::min(length, SKIPPED_AT_ONCE))).size();
				if(skipped == 0) return false;
				length -= static_cast<long long>(skipped);
			}
			return true;
		}

		// Compressed content is read to its end, where most formats have their checksum.
		void finish() {
			if(isPlain) return;
			while(!stream->chunk().empty()) continue;
			requireSound();
		}

		[[noreturn]] void failCutOff() const {
			requireSound();
			fail(shown() + " ends in the middle of an entry");
		}

	private:
		std::string path;
		bool isPlain = false;
		std::unique_ptr<byteStream> stream;

		void requireSound() const {
			if(!stream->isSound()) fail(shown() + " does not decompress: " + files::lastProblem());
		}
	};

	// One tar member's content: its size in bytes, then padding to the next block.
	class tarBody : public byteStream {
	public:
		tarBody(tarStream& stream, long long size) : stream(stream), left(size) {
			const long long block = static_cast<long long>(BLOCK);
			padding = (block - left % block) % block;
		}

		std::string whole() {
			if(left > METADATA_LIMIT) fail(stream.shown() + " has a metadata header over 1MB");
			return rest();
		}

		void skipRest() {
			if(!stream.skip(left)) stream.failCutOff();
			stream.skip(padding);
		}

	protected:
		long long fill(char* into, std::size_t size) override {
			if(left == 0) return 0;
			const long long wanted = std::min(left, static_cast<long long>(size));
			const std::string bytes = stream.read(static_cast<std::size_t>(wanted));
			if(bytes.empty()) stream.failCutOff();
			left -= static_cast<long long>(bytes.size());
			return static_cast<long long>(bytes.copy(into, size));
		}

	private:
		tarStream& stream;
		long long left;
		long long padding;
	};

	struct headerField {
		std::size_t offset;
		std::size_t length;
	};
	constexpr headerField NAME = {0, 100};
	constexpr headerField MODE = {100, 8};
	constexpr headerField SIZE = {124, 12};
	constexpr headerField MODIFIED = {136, 12};
	constexpr headerField CHECKSUM = {148, 8};
	constexpr std::size_t TYPE_OFFSET = 156;
	constexpr char HARD_LINK_TYPE = '1';
	// GNU's type for a file kept without its holes.
	constexpr char SPARSE_TYPE = 'S';
	// GNU's type for a folder of an incremental backup, whose content is a list of the names in it.
	constexpr char LISTED_FOLDER_TYPE = 'D';
	constexpr headerField TARGET = {157, 100};
	// With the byte after "ustar": a space there is GNU's own format, which has other fields where the prefix would be.
	constexpr headerField MAGIC = {257, 6};
	constexpr headerField PREFIX = {345, 155};

	// Up to the first NUL.
	std::string textAt(const std::string& block, const headerField& field) {
		const std::string text = block.substr(field.offset, field.length);
		return text.substr(0, text.find('\0'));
	}

	// 0 for no digits at all, -1 for a text that is no such number or one too large.
	long long wholeNumber(const std::string& digits, int base) {
		if(digits.empty()) return 0;
		long long number = 0;
		const char* end = digits.data() + digits.size();
		const std::from_chars_result read = std::from_chars(digits.data(), end, number, base);
		if(read.ec != std::errc() || read.ptr != end || number < 0) return -1;
		return number;
	}

	// GNU's base-256 form, for sizes past 8GB and times before 1970: in two's complement, less the highest bit, which
	// marks the form. -1 for one too large.
	long long binaryNumber(const std::string& bytes) {
		constexpr long long BASE = 256;
		const int first = static_cast<unsigned char>(bytes[0]);
		long long number = (first & 0x3F) - (first & 0x40);
		for(const char byte : bytes.substr(1)) {
			if(number > std::numeric_limits<long long>::max() / BASE) return -1;
			if(number < std::numeric_limits<long long>::min() / BASE) return -1;
			number = number * BASE + static_cast<unsigned char>(byte);
		}
		return number;
	}

	// An octal field or a binary one; -1 when it is neither.
	long long numberAt(const std::string& block, const headerField& field) {
		const std::string bytes = block.substr(field.offset, field.length);
		if((static_cast<unsigned char>(bytes[0]) & 0x80) != 0) return binaryNumber(bytes);
		return wholeNumber(text::trim(bytes, std::string_view(" \0", 2)), 8);
	}

	// The header's bytes summed with the checksum field read as spaces.
	bool checksumMatches(const std::string& block) {
		std::string blanked = block;
		blanked.replace(CHECKSUM.offset, CHECKSUM.length, CHECKSUM.length, ' ');
		const long long sum = std::accumulate(blanked.begin(), blanked.end(), 0LL,
			[](long long total, char byte) { return total + static_cast<unsigned char>(byte); });
		return sum == numberAt(block, CHECKSUM);
	}

	// Some old programs leave the field blank.
	long long modeOf(const std::string& block) {
		const std::string field = block.substr(MODE.offset, MODE.length);
		if(text::trim(field, std::string_view(" \0", 2)).empty()) return archiveEntry::NO_MODE;
		return numberAt(block, MODE);
	}

	// The oldest tars have no type for a folder: it is a file whose name ends in a slash.
	archiveEntry::kind kindOf(char typeFlag, const std::string& name) {
		if(typeFlag == '0' || typeFlag == '\0' || typeFlag == '7') {
			if(text::endsWith(name, "/")) return archiveEntry::kind::folder;
			return archiveEntry::kind::file;
		}
		if(typeFlag == HARD_LINK_TYPE) return archiveEntry::kind::hardlink;
		if(typeFlag == '2') return archiveEntry::kind::link;
		if(typeFlag == '5' || typeFlag == LISTED_FOLDER_TYPE) return archiveEntry::kind::folder;
		return archiveEntry::kind::special;
	}

	// The fields a metadata member sets for the entry after it: GNU's L (a long name) and K (a long link target), and
	// the records of a pax x header. A global pax header (g) changes no name, so it is read past.
	class describedFields {
	public:
		static bool isMetadata(char typeFlag) { return text::contains("LKxg", std::string_view(&typeFlag, 1)); }

		void read(char typeFlag, const std::string& data) {
			if(typeFlag == 'L') name = text::trimRight(data, std::string_view("\0", 1));
			if(typeFlag == 'K') target = text::trimRight(data, std::string_view("\0", 1));
			if(typeFlag == 'x') readRecords(data);
		}

		std::optional<std::string> name;
		std::optional<std::string> target;
		// -1 for one that is no number.
		std::optional<long long> size;
		// Its content is a map of the holes and what lies between them.
		bool isSparse = false;

	private:
		// "LENGTH key=value\n" records, the length counting the whole record. A value may end in line breaks too.
		void readRecords(const std::string& data) {
			std::size_t offset = 0;
			while(offset < data.size()) {
				const std::size_t space = data.find(' ', offset);
				if(space == text::npos) return;
				const long long length = text::toInteger(data.substr(offset, space - offset));
				if(length <= 0 || length > METADATA_LIMIT) return;
				const std::size_t next = offset + static_cast<std::size_t>(length);
				if(next > data.size() || data[next - 1] != '\n') return;
				if(next > space + 1) readRecord(data.substr(space + 1, next - space - 2));
				offset = next;
			}
		}

		void readRecord(const std::string& record) {
			const std::size_t equals = record.find('=');
			if(equals == text::npos) return;
			const std::string key = record.substr(0, equals);
			const std::string value = record.substr(equals + 1);
			if(key == "path") name = value;
			if(key == "linkpath") target = value;
			if(key == "size") size = wholeNumber(value, 10);
			if(text::startsWith(key, "GNU.sparse.")) isSparse = true;
		}
	};

	// A hard link to a symlink is one more symlink that leads where that one does.
	void nameLinksAsSuch(archiveEntries& entries) {
		std::unordered_map<std::string, std::string> targets;
		for(archiveEntry& entry : entries) {
			const auto linked = targets.find(entry.linkedName());
			if(entry.type == archiveEntry::kind::hardlink && linked != targets.end()) {
				entry.type = archiveEntry::kind::link;
				entry.target = linked->second;
			}
			if(entry.type == archiveEntry::kind::link) {
				targets[entry.name] = entry.target;
			} else {
				targets.erase(entry.name);
			}
		}
	}

	class tarReader : public archiveReader {
	public:
		tarReader(const std::string& path, const std::string& name) : path(path), name(name) {}

		archiveEntries entries() override {
			archiveEntries found;
			walk([&](const archiveEntry& entry, byteStream&) {
				entry.requireReadableNames();
				found.push_back(entry);
			});
			nameLinksAsSuch(found);
			return found;
		}

		void eachFile(const visitor& visit) override {
			walk([&](const archiveEntry& entry, byteStream& body) {
				if(entry.type == archiveEntry::kind::file) visit(entry, body);
			});
		}

	private:
		std::string path;
		std::string name;

		void walk(const visitor& visit) const {
			tarStream stream(path, name);
			describedFields described;
			std::string block = stream.read(BLOCK);
			while(block.size() == BLOCK && block.find_first_not_of('\0') != text::npos) {
				if(!checksumMatches(block)) {
					fail(stream.shown() + " is not a tar archive, or it is damaged (a header checksum does not match)");
				}
				const char typeFlag = block[TYPE_OFFSET];
				if(describedFields::isMetadata(typeFlag)) {
					tarBody body(stream, soundSize(stream, textAt(block, NAME), numberAt(block, SIZE)));
					described.read(typeFlag, body.whole());
					body.skipRest();
				} else {
					const long long size = soundSize(stream, nameOf(block, described), contentSizeOf(block, described));
					const archiveEntry entry = entryOf(block, described);
					if(typeFlag == SPARSE_TYPE || described.isSparse) {
						fail(stream.shown() + " holds " + entry.name
							+ " as a sparse file, which ft cannot read; use tar for it");
					}
					tarBody body(stream, size);
					described = describedFields();
					visit(entry, body);
					body.skipRest();
				}
				block = stream.read(BLOCK);
			}
			stream.finish();
			if(!block.empty() && block.size() < BLOCK) stream.failCutOff();
		}

		// Without a size nobody can tell where the next entry starts.
		static long long soundSize(const tarStream& stream, const std::string& name, long long size) {
			if(size >= 0) return size;
			fail(stream.shown() + " is damaged: the size of " + shownPath::onOneLine(name) + " is not valid");
		}

		// Some programs record for a hard link the size of the file it links to, though no content follows.
		static long long contentSizeOf(const std::string& block, const describedFields& described) {
			if(block[TYPE_OFFSET] == HARD_LINK_TYPE) return 0;
			return described.size.value_or(numberAt(block, SIZE));
		}

		static std::string nameOf(const std::string& block, const describedFields& described) {
			if(described.name) return *described.name;
			const std::string name = textAt(block, NAME);
			std::string prefix;
			if(textAt(block, MAGIC) == "ustar") prefix = textAt(block, PREFIX);
			if(prefix.empty()) return name;
			return prefix + "/" + name;
		}

		static archiveEntry entryOf(const std::string& block, const describedFields& described) {
			const std::string name = nameOf(block, described);
			const archiveEntry::kind type = kindOf(block[TYPE_OFFSET], name);
			long long size = contentSizeOf(block, described);
			if(type == archiveEntry::kind::folder) size = 0;
			return archiveEntry::make(name, type, size, modeOf(block), numberAt(block, MODIFIED),
				described.target.value_or(textAt(block, TARGET)));
		}
	};
}

std::unique_ptr<archiveReader> tarArchive::reader(const std::string& path, const std::string& name) {
	return std::make_unique<tarReader>(path, name);
}
