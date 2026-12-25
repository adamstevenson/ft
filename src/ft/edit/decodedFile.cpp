#include "decodedFile.h"

#include "compression.h"
#include "encodingFacts.h"
#include "fail.h"
#include "files.h"
#include "legacyCharset.h"
#include "shownPath.h"
#include "wording.h"

namespace {
	// After the name of the format.
	constexpr std::string_view COMPRESSED = "-compressed";
	// A file that ends within this many bytes is opened once to learn its encoding.
	constexpr std::size_t HEAD_BYTES = 65536;
	// The most text one compressed file is decompressed to.
	constexpr std::size_t MOST_TEXT_BYTES = 268435456;

	std::string firstBytes(const std::string& path, std::size_t length) {
		if(!files::isFile(path)) return "";
		return files::readPart(path, 0, length).value_or("");
	}

	[[noreturn]] void failToRead(const std::string& path) {
		fail("cannot read " + shownPath::of(path) + ": " + files::lastProblem());
	}

	std::string bytesOf(const std::string& path) {
		std::optional<std::string> bytes = files::read(path);
		if(!bytes) failToRead(path);
		return std::move(*bytes);
	}

	// Of a stream just read this far, before another call has a problem of its own.
	std::string damageIn(const byteStream& stream, std::size_t length) {
		if(!stream.isSound()) return "does not decompress: " + files::lastProblem();
		if(length > MOST_TEXT_BYTES) return "holds over " + byteSize::label(MOST_TEXT_BYTES) + " of text";
		return "";
	}

	std::string decompressed(const std::string& path, const std::string& format) {
		const std::unique_ptr<byteStream> stream = compression::openedFile(path, format);
		if(!stream) failToRead(path);
		std::string text = stream->read(MOST_TEXT_BYTES + 1);
		const std::string damage = damageIn(*stream, text.size());
		if(!damage.empty()) fail(shownPath::of(path) + " is " + format + std::string(COMPRESSED) + " but " + damage);
		return text;
	}
}

bool decodedFile::looksBinary(std::string_view head) {
	return text::contains(head.substr(0, SNIFF_BYTES), std::string_view("\0", 1));
}

std::string decodedFile::headOf(const std::string& path) {
	return firstBytes(path, HEAD_BYTES);
}

std::string decodedFile::headOfRegular(const std::string& path) {
	return files::readPart(path, 0, HEAD_BYTES).value_or("");
}

bool decodedFile::isWhole(std::string_view head) {
	return head.size() < HEAD_BYTES;
}

std::string decodedFile::encodingOf(const std::string& path) {
	return encodingOf(path, headOf(path));
}

std::string decodedFile::encodingOf(const std::string& path, std::string_view head) {
	const std::string format = compressionIn(path, head);
	if(!format.empty()) return format + std::string(COMPRESSED);
	const std::string wide = encodingFacts::wideMarkIn(head);
	if(!wide.empty()) return wide;
	if(isWhole(head)) return legacyCharset::of(head);
	return legacyCharset::ofFile(path);
}

std::string decodedFile::compressionOf(const std::string& path) {
	return compressionIn(path, headOf(path));
}

std::string decodedFile::compressionIn(const std::string& path, std::string_view head) {
	return compression::formatOf(path, head);
}

bool decodedFile::isCompression(std::string_view encoding) {
	return encoding.ends_with(COMPRESSED);
}

std::string decodedFile::damageOf(const std::string& path) {
	const std::unique_ptr<byteStream> stream = compression::openedFile(path, compressionOf(path));
	if(!stream) return files::lastProblem();
	std::size_t length = 0;
	std::size_t taken = stream->chunk().size();
	while(taken > 0 && length <= MOST_TEXT_BYTES) {
		length += taken;
		taken = stream->chunk().size();
	}
	return damageIn(*stream, length);
}

bool decodedFile::readsAsText(const std::string& path) {
	const std::string head = headOf(path);
	const std::string format = compressionIn(path, head);
	if(format.empty()) return !encodingOf(path, head).empty();
	const std::unique_ptr<byteStream> stream = compression::openedFile(path, format);
	return stream && !looksBinary(stream->read(SNIFF_BYTES));
}

bool decodedFile::holdsText(const std::string& path) {
	return holdsText(path, headOf(path));
}

bool decodedFile::holdsText(const std::string& path, std::string_view head) {
	const bool isPlain = !looksBinary(head) && compressionIn(path, head).empty();
	return isPlain || readsAsText(path);
}

std::string decodedFile::text(const std::string& path) {
	std::string head = headOf(path);
	const std::string encoding = encodingOf(path, head);
	if(encoding.empty() && !head.empty() && isWhole(head)) return head;
	if(encoding.empty()) return bytesOf(path);
	if(isCompression(encoding)) return decompressed(path, compressionIn(path, head));
	if(legacyCharset::isOne(encoding)) return legacyCharset::toUtf8(bytesOf(path), encoding);
	return encodingFacts::ofFile(path).toUtf8("").bytes;
}

std::unique_ptr<byteStream> decodedFile::open(const std::string& path) {
	std::string head = headOf(path);
	if(!encodingOf(path, head).empty()) return byteStream::ofText(text(path));
	if(!head.empty() && isWhole(head)) return byteStream::ofText(std::move(head));
	std::unique_ptr<byteStream> stream = byteStream::ofFile(path);
	if(!stream) failToRead(path);
	return stream;
}

std::string decodedFile::howRead(const std::string& path) {
	const std::string encoding = encodingOf(path);
	if(encoding.empty()) return "";
	if(isCompression(encoding)) return encoding + ", read decompressed";
	if(legacyCharset::isOne(encoding)) return legacyCharset::howRead(encoding);
	return encoding + " decoded to UTF-8";
}
