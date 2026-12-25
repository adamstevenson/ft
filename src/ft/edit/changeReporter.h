#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class streamWriter;

// The changes of one file as --diff shows them: the unified diff, or the first of them for a large file.
class changeReporter {
public:
	// Without --diff nothing is shown, so no change is kept.
	explicit changeReporter(bool isShown) : isShown(isShown) {}

	// One place where the old text, a line or several, became the new one, by this many replacements.
	void recordChange(long long lineNumber, std::string_view oldText, std::string_view newText, long long count = 1);
	// Counts changes that are not shown one by one.
	void recordUnsampledChange() { changeTotal++; }
	bool wantsSamples() const;
	// Makes the diff while the old file is still in its place. The writer holds the new content.
	void compare(const std::string& path, long long originalSize, streamWriter& writer);
	void show() const;

private:
	std::string asUtf8(const std::string& bytes) const;

	struct sample {
		long long line;
		std::string oldText;
		std::string newText;
	};

	bool isShown;
	std::vector<sample> samples;
	long long changeTotal = 0;
	// Of the file, when that is not UTF-8, as what is shown is.
	std::string charset;
	// Nothing for a file whose samples are shown in its place.
	std::optional<std::string> diff;
};
