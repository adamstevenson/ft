#pragma once
#include <string>

// A path as given on the command line.
class givenPath {
public:
	// Less a trailing slash or /. (base + "." arrives as dir/.). The root stays /.
	static std::string tidy(const std::string& path);
	// Where a path lies that was given relative to the base; an absolute one, or one with no base, is itself.
	static std::string under(const std::string& base, const std::string& path);
	// The tidied path, which must name something (a broken symlink counts).
	static std::string existing(const std::string& path);
	// Refuses a path to be created that is longer than the system takes, or whose new part holds a line break or a
	// call's markup: it took in the parameter after it. Measured: Haiku 4.5 wrote a whole file to
	// 'a.php",<line break><parameter name="force">true'.
	static void requireCreatable(const std::string& path);
};
