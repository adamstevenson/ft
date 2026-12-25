#pragma once
#include "testCase.h"

#include <string>
#include <utility>
#include <vector>

// Files of every format ft knows with the lines it is to find in them, in the groups src/ft/format has. A new format
// gets an entry in the list of its group.
namespace formatSamples {
	// What is asked for, and the lines that answer it: "3-7", or "2" for one line.
	using spans = std::vector<std::pair<std::string, std::string>>;

	struct sample {
		std::string name;
		std::string content;
		// The lines outline lists.
		std::string outline;
		// The lines def reads for a name.
		spans declared;
		// The lines show --around reads for a pattern.
		spans around = {};
	};

	// One with texts, patterns or pages in it that hold braces and quotes.
	struct trickySample {
		std::string name;
		std::string content;
		spans declared;
		spans around;
	};

	extern const std::vector<sample> SCRIPTS;
	extern const std::vector<trickySample> TRICKY_SCRIPTS;
	extern const std::vector<sample> COMPILED;
	extern const std::vector<trickySample> TRICKY_COMPILED;
	extern const std::vector<sample> PAGES;
	extern const std::vector<trickySample> TRICKY_PAGES;
	extern const std::vector<sample> DATA;
	extern const std::vector<trickySample> TRICKY_DATA;
	extern const std::vector<sample> SERVERS;
	extern const std::vector<trickySample> TRICKY_SERVERS;

	void check(testCase& test, const std::vector<sample>& samples);
	void check(testCase& test, const std::vector<trickySample>& samples);
	// Every sample above, written to the test's folder.
	void writeAll(testCase& test);

	// The lines def read, or what it said.
	std::string definedSpan(const programAnswer& answer);
}
