#include "byteStream.h"

#include "files.h"

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>

namespace {
	constexpr std::size_t BUFFER_BYTES = 64 * 1024;

	class fileStream : public byteStream {
	public:
		explicit fileStream(int descriptor) : descriptor(descriptor) {}
		~fileStream() override {
			if(descriptor != STDIN_FILENO) ::close(descriptor);
		}

		bool moveTo(long long offset) override {
			if(::lseek(descriptor, static_cast<off_t>(offset), SEEK_SET) < 0) {
				files::setSystemProblem();
				return false;
			}
			restartAt(offset);
			return true;
		}

	protected:
		long long fill(char* into, std::size_t size) override {
			while(true) {
				const ssize_t received = ::read(descriptor, into, size);
				if(received < 0 && errno == EINTR) continue;
				if(received < 0) files::setSystemProblem();
				return received;
			}
		}

	private:
		int descriptor;
	};

	class relayedStream : public byteStream {
	public:
		explicit relayedStream(byteStream& source) : source(source) {}

	protected:
		long long fill(char* into, std::size_t size) override {
			if(left.empty()) left = source.chunk();
			if(!source.isSound()) return -1;
			const std::size_t given = left.copy(into, size);
			left.remove_prefix(given);
			return static_cast<long long>(given);
		}

	private:
		byteStream& source;
		std::string_view left;
	};

	class textStream : public byteStream {
	public:
		explicit textStream(std::string text) : text(std::move(text)) {}

		bool moveTo(long long offset) override {
			next = std::min(static_cast<std::size_t>(offset), text.size());
			restartAt(offset);
			return true;
		}

	protected:
		long long fill(char* into, std::size_t size) override {
			const std::size_t given = std::min(size, text.size() - next);
			text.copy(into, given, next);
			next += given;
			return static_cast<long long>(given);
		}

	private:
		std::string text;
		std::size_t next = 0;
	};
}

std::unique_ptr<byteStream> byteStream::ofFile(const std::string& path) {
	const int descriptor = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
	if(descriptor < 0) {
		files::setSystemProblem();
		return nullptr;
	}
	return std::make_unique<fileStream>(descriptor);
}

std::unique_ptr<byteStream> byteStream::ofText(std::string text) {
	return std::make_unique<textStream>(std::move(text));
}

std::unique_ptr<byteStream> byteStream::ofInput() {
	return std::make_unique<fileStream>(STDIN_FILENO);
}

std::unique_ptr<byteStream> byteStream::relaying(byteStream& source) {
	return std::make_unique<relayedStream>(source);
}

bool byteStream::moveTo(long long) {
	files::setProblem("this stream cannot be moved in");
	return false;
}

void byteStream::restartAt(long long offset) {
	held = 0;
	at = 0;
	passed = offset;
}

bool byteStream::refill() {
	if(!buffer) buffer = std::make_unique_for_overwrite<char[]>(BUFFER_BYTES);
	passed += static_cast<long long>(held);
	at = 0;
	const long long received = fill(buffer.get(), BUFFER_BYTES);
	if(received < 0) sound = false;
	held = static_cast<std::size_t>(std::max(received, 0LL));
	return held > 0;
}

bool byteStream::nextLine(std::string_view& line) {
	line = {};
	joined.clear();
	if(at >= held && !refill()) return false;
	while(true) {
		const std::string_view left(buffer.get() + at, held - at);
		const std::size_t newline = left.find('\n');
		if(newline != std::string_view::npos) {
			at += newline + 1;
			line = left.substr(0, newline + 1);
			if(joined.empty()) return true;
			joined += line;
			break;
		}
		joined += left;
		at = held;
		if(!refill()) break;
	}
	line = joined;
	return true;
}

bool byteStream::nextLine(std::string& line) {
	std::string_view next;
	const bool isFound = nextLine(next);
	if(joined.empty()) {
		line.assign(next);
	} else {
		// Handed over, so that the stream does not go on holding a long line.
		line = std::move(joined);
		joined.clear();
	}
	return isFound;
}

std::string byteStream::read(std::size_t length) {
	std::string bytes;
	read(length, bytes);
	return bytes;
}

std::size_t byteStream::read(std::size_t length, std::string& into) {
	std::size_t added = 0;
	while(added < length && (at < held || refill())) {
		const std::size_t taken = std::min(length - added, held - at);
		into.append(buffer.get() + at, taken);
		at += taken;
		added += taken;
	}
	return added;
}

std::string_view byteStream::chunk() {
	if(at >= held && !refill()) return {};
	const std::string_view next(buffer.get() + at, held - at);
	at = held;
	return next;
}

std::string byteStream::rest() {
	return read(SIZE_MAX);
}
