#pragma once
#include "text.h"

#include <concepts>
#include <string>

// "1 file", "3 files".
class quantity {
public:
	template<std::integral Count>
	static std::string of(Count count, const std::string& singular, const std::string& plural) {
		if(count == 1) return "1 " + singular;
		return std::to_string(count) + " " + plural;
	}
	// The same with the count in groups: "12,480 lines".
	static std::string readable(long long count, const std::string& singular, const std::string& plural);
};

// Names for one line of a report: the first of them, then how many more.
class briefList {
public:
	static constexpr std::size_t LIMIT = 20;

	static std::string of(const Strings& texts, std::size_t most = LIMIT);
	static std::string ofPaths(const Strings& paths);
	// "read", "read and write", "read, write and execute".
	static std::string joined(const Strings& words);
};

// How long something took or has run, in the short forms ft prints.
class duration {
public:
	// 0.4s: a measured wait, to a tenth of a second.
	static std::string measured(double seconds);
	static long long millisecondsSince(double started);
	// 45s, 14m30s, 2h05m, 3d04h: two units at most, the way etime reads at a glance.
	static std::string age(long long seconds);
	// "14m30s ago" for an epoch second, or "in the future, by 3d04h", as a file may be dated.
	static std::string ago(long long moment);
};

// A byte count on a reader's scale (B, KB, MB, GB, TB) instead of a number anyone counts, and back; and a
// file's size to the byte, as every listing and verdict shows it, so no second call asks for the number.
class byteSize {
public:
	static std::string label(long long bytes);
	// "600 bytes", "20480 bytes", "1048576 bytes (1MB)": a size to the byte, for a sentence.
	static std::string exact(long long bytes);
	// The same for text already inside parentheses: "1048576 bytes, 1MB".
	static std::string exactWithin(long long bytes);
	// "500M", "1.5G", "10k", "2048", find's "4096c" in bytes; the units count in 1024s, as df and du count them.
	// A size past the largest number is that number, which is over the size of every file and disk.
	static long long parse(const std::string& text, const std::string& flag);
	// A size as the caller wrote it, in ft's spelling: 1k is 1KB, 500M is 500MB, 2048 and 2048c are 2048B.
	static std::string spelled(const std::string& text);
};

// Cuts in UTF-8 text at a byte count.
class utf8Text {
public:
	// The text cut to width bytes and marked …, on a character boundary; 0 keeps it whole.
	static std::string clipped(std::string_view text, std::size_t width);
	// Cut in the MIDDLE to about width bytes, so the head and the tail both stay.
	static std::string middleClipped(std::string_view text, std::size_t width);
	// A clip counts bytes, so a cut can land inside a character. The offset walks back onto a character start,
	// which keeps the output valid UTF-8.
	static std::size_t charStart(std::string_view text, std::size_t offset);
};

// Text as lines.
class textLines {
public:
	// The lines of a text, its newlines at the end left out; none for a text of newlines only.
	static Strings of(std::string_view text);
	// The lines that hold more than blanks.
	static Strings filled(Strings lines);
	static long long breaksIn(std::string_view text);
	// How many lines it is; the last one counts with a newline at its end or without.
	static long long countIn(std::string_view text);
};

// A whole number given as a flag or argument, below 0 too. One past the largest number is that number.
class wholeNumber {
public:
	static long long of(const std::string& value, const std::string& flag);
};

// A whole number from 1 up to a limit, given as a flag or argument: a port, a pid.
class positiveNumber {
public:
	static long long from(const std::string& value, const std::string& flag, long long most);
	// The same, but one over the most is lowered to it, and the answer says so.
	static long long loweredTo(const std::string& value, const std::string& flag, long long most);
};

// A number of seconds given as a flag, from the least up to the most; one over the most is lowered to it, and the
// answer says so.
class givenSeconds {
public:
	static double from(const std::string& value, const std::string& flag, double least, double most);
};
