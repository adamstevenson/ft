#pragma once
#include <functional>
#include <optional>
#include <string>

// A large file cut at line ends into stretches, so that several threads each read some of its lines.
namespace fileStretch {
	// A smaller file is read whole sooner than in stretches.
	constexpr long long LEAST_FILE_BYTES = 2097152;

	struct lines {
		// The offsets of the first of them in the file and past the last.
		long long start = 0;
		long long end = 0;
		std::string text;
		// The bytes before the first of them: the stretch's own, which are of a line that starts in an earlier one, and a
		// few before those, for what lies across the place where two stretches meet.
		std::string before;

		// Whether the text lacks the rest of the last line.
		bool isCut() const { return start + static_cast<long long>(text.size()) < end; }
	};

	// The stretches of a file of this size.
	std::size_t countIn(long long size);
	// The lines that start in one stretch, the last of them cut where it runs on for over mostOverrun bytes past the
	// stretch. Nothing when it cannot be read or does not hold that many bytes any more, with the reason in
	// files::lastProblem().
	std::optional<lines> read(const std::string& path, std::size_t stretch, long long size, long long mostOverrun);
	// Calls work from several threads, with each stretch and the text of its lines, and join with every stretch in order,
	// one at a time, once its work is done. A file that cannot be read, or loses bytes meanwhile, is an error.
	void each(const std::string& path, long long size,
		const std::function<void(std::size_t stretch, std::string text)>& work,
		const std::function<void(std::size_t stretch)>& join);
}
