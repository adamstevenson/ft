#pragma once
#include <string>
#include <vector>

// Compressed content that was read although something else follows it, as gzip and bzip2 files may carry. The readers
// take no notice, so this keeps what the answer has to tell. Any thread may add one.
namespace unreadTails {
	struct tail {
		// '' for content that came from no file.
		std::string path;
		std::string format;

		bool operator==(const tail& other) const = default;
	};

	// Content read twice is kept once.
	void add(const tail& found);
	// All of them, which are forgotten with that.
	std::vector<tail> taken();
}
