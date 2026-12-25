#pragma once
#include <optional>
#include <string>
#include <string_view>

// A text that writes something another way than the file it goes into does.
struct habitBreak {
	std::string usual;
	std::string stray;
	long long uses;
	long long strayUses;
	// Where the text first does so.
	std::size_t at;

	// "it writes ') {' where this file has '){' 59 times and never ') {'; ...", with the line at this place of a text as
	// the file would write it; '' when that line does not hold the stray way, or not any more.
	std::string words(std::string_view text, std::size_t place) const;
};

// One way of writing something that a file keeps to, which an edit that writes it another way breaks unseen.
class fileHabit {
public:
	// leastUses: the fewest uses that make it a habit of the file's.
	fileHabit(const std::string& usual, long long leastUses);

	// Nothing when the written text does not hold the stray way, or the file has it already.
	std::optional<habitBreak> brokenBy(const std::string& stray, const std::string& file,
		const std::string& written) const;

private:
	std::string usual;
	long long leastUses;
};
