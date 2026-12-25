#include "decodedStream.h"

#include "compression.h"
#include "decodedFile.h"
#include "files.h"
#include "fileStretch.h"

std::unique_ptr<byteStream> decodedStream::open(const std::string& path) {
	const std::string format = decodedFile::compressionOf(path);
	if(format.empty()) return decodedFile::open(path);
	std::unique_ptr<byteStream> stream = compression::openedFile(path, format);
	if(stream) return stream;
	return decodedFile::open(path);
}

long long decodedStream::sizeInStretches(const std::string& path) {
	const std::optional<struct stat> status = files::status(path);
	if(!status || !S_ISREG(status->st_mode)) return 0;
	const long long size = static_cast<long long>(status->st_size);
	if(size < fileStretch::LEAST_FILE_BYTES || !decodedFile::encodingOf(path).empty()) return 0;
	return size;
}

void decodedStream::requireWhole(const byteStream& stream, const std::string& path) {
	// Read whole, the file is refused with the reason.
	if(!stream.isSound()) decodedFile::text(path);
}
