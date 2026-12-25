#pragma once
#include <memory>
#include <string>
#include <string_view>

// Bytes read in order, from a file or a text already in memory, at constant memory; compression::unpacked() gives one
// of a compressed file's content.
class byteStream {
public:
	virtual ~byteStream() = default;

	// Nothing when it cannot be opened, with the reason in files::lastProblem().
	static std::unique_ptr<byteStream> ofFile(const std::string& path);
	static std::unique_ptr<byteStream> ofText(std::string text);
	static std::unique_ptr<byteStream> ofInput();
	// What another stream still holds, for one that has to outlive its reader.
	static std::unique_ptr<byteStream> relaying(byteStream& source);

	// The next line with its line ending; false at the end. The view holds until the next call on this
	// stream, and nothing is copied for a line that lies whole in the buffer.
	bool nextLine(std::string_view& line);
	// The same into a text of the caller's own, whose room is used again.
	bool nextLine(std::string& line);
	// Up to this many bytes, fewer only at the end.
	std::string read(std::size_t length);
	// The same added to a text of the caller's own, whose room is used again: how many.
	std::size_t read(std::size_t length, std::string& into);
	// The next bytes at hand, whatever their number, empty at the end; the view holds until the next call.
	std::string_view chunk();
	std::string rest();
	// The offset of the next byte.
	long long position() const { return passed + static_cast<long long>(at); }
	virtual bool moveTo(long long offset);
	// False once a read failed, as one of a damaged compressed file does.
	bool isSound() const { return sound; }

protected:
	// Fills into with up to size bytes: how many, 0 at the end, below 0 for a failure.
	virtual long long fill(char* into, std::size_t size) = 0;
	void restartAt(long long offset);

private:
	std::unique_ptr<char[]> buffer;
	std::size_t held = 0;
	std::size_t at = 0;
	long long passed = 0;
	bool sound = true;
	// A line that runs past the end of the buffer is put together here.
	std::string joined;

	bool refill();
};
