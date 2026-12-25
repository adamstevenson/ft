#include "streamWriter.h"

#include "fail.h"
#include "files.h"
#include "lockPatience.h"
#include "replacedFile.h"

#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

namespace {
	constexpr std::size_t MOST_HELD_BYTES = 1024 * 1024;
	constexpr int LOCK_ATTEMPTS = 50;
	constexpr double LOCK_PAUSE = 0.02;
	const std::string CHANGED = "it was changed by another program after it was read, so try again";

	// A lock on a file from the last look at it to its replacement, so that of two edits at once the later one sees what
	// the earlier one put there. A program that never gives up its own lock is not waited for: the edit goes on without.
	class replacingTurn {
	public:
		explicit replacingTurn(const std::string& path)
			: descriptor(::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC)) {
			if(descriptor < 0) return;
			for(int attempt = 0; attempt < LOCK_ATTEMPTS; attempt++) {
				if(::flock(descriptor, LOCK_EX | LOCK_NB) == 0 || errno != EWOULDBLOCK) return;
				if(!lockPatience::waits(LOCK_PAUSE)) return;
			}
		}

		~replacingTurn() {
			if(descriptor >= 0) ::close(descriptor);
		}

		replacingTurn(const replacingTurn&) = delete;
		replacingTurn& operator=(const replacingTurn&) = delete;

	private:
		int descriptor;
	};
}

streamWriter::streamWriter(const std::string& path, const std::string& dominantTerminator)
	: streamWriter(path, dominantTerminator, fileVersion::of(path)) {}

streamWriter::streamWriter(const std::string& path, const std::string& dominantTerminator, const fileVersion& read)
	: targetPath(path), dominant(dominantTerminator), original(read) {}

std::string streamWriter::rewrite(const std::string& path, std::string_view bytes) {
	return rewrite(path, bytes, fileVersion::of(path));
}

std::string streamWriter::rewrite(const std::string& path, std::string_view bytes, const fileVersion& read) {
	streamWriter writer(path, "", read);
	writer.writeRaw(bytes);
	return writer.commit();
}

void streamWriter::writeLine(std::string_view content, std::string_view terminator) {
	writeWaitingTerminator();
	writeRaw(content);
	waitingTerminator = terminator;
	if(terminator.empty()) waitingTerminator = dominant;
}

void streamWriter::writeRaw(std::string_view bytes) {
	if(held.size() + bytes.size() > MOST_HELD_BYTES) {
		store(held);
		held.clear();
	}
	if(bytes.size() > MOST_HELD_BYTES) {
		store(bytes);
	} else {
		held += bytes;
	}
}

void streamWriter::store(std::string_view bytes) {
	if(!replacement) replacement.emplace(targetPath);
	if(replacement->path().empty()) fail("cannot create temp file next to " + targetPath + ": " + files::lastProblem());
	if(!replacement->append(bytes)) fail("cannot write next to " + targetPath + ": " + files::lastProblem());
}

void streamWriter::keepStart(long long length) {
	const std::unique_ptr<byteStream> source = byteStream::ofFile(targetPath);
	while(source && length > 0) {
		const std::string_view bytes = source->chunk().substr(0, static_cast<std::size_t>(length));
		if(bytes.empty()) break;
		writeRaw(bytes);
		length -= static_cast<long long>(bytes.size());
	}
	if(!source || !source->isSound()) fail("cannot read: " + targetPath + ": " + files::lastProblem());
	if(length > 0 || !original.isCurrent()) fail("cannot read: " + targetPath + ": " + CHANGED);
}

void streamWriter::absorbStream(byteStream& source) {
	std::string_view bytes = source.chunk();
	if(!bytes.empty()) writeWaitingTerminator();
	while(!bytes.empty()) {
		writeRaw(bytes);
		bytes = source.chunk();
	}
}

void streamWriter::writeWaitingTerminator() {
	writeRaw(waitingTerminator);
	waitingTerminator.clear();
}

void streamWriter::finish(bool hadTrailingTerminator) {
	if(hadTrailingTerminator) writeWaitingTerminator();
}

const std::string& streamWriter::settle() {
	if(!replacement || !held.empty()) store(held);
	held = std::string();
	return replacement->path();
}

streamWriter::placing streamWriter::place() {
	settle();
	const replacingTurn untilReplaced(targetPath);
	if(!original.isCurrent()) return {"cannot replace: " + targetPath + ": " + CHANGED, ""};
	const replacedFile target(targetPath);
	if(!target.exists() || !target.giveWayTo(*replacement, target.mode())) {
		return {"cannot replace: " + targetPath + ": " + files::lastProblem(), ""};
	}
	return {"", target.changeNote()};
}

std::string streamWriter::commit() {
	const placing placed = place();
	if(!placed.problem.empty()) fail(placed.problem);
	return placed.note;
}

void streamWriter::discard() {
	held = std::string();
	replacement.reset();
}
