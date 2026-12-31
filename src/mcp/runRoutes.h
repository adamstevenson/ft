#pragma once
#include "text.h"

#include <string>

// Where a program sent to the wrong runner belongs: ft_run runs PHP, ft_exec every other program on its list, and
// ft_test runs a test suite and reports its counts. A call that names a program, a file or code of another language has
// one meaning, so it is run as that.
class runRoutes {
public:
	// Inline PHP without the <?php it may open with, as php -r takes it.
	static std::string withoutOpenTag(const std::string& code);
	// The program that runs the file, and the file; the file alone when it names a program itself; none for PHP.
	static Strings forFile(const std::string& file);
	// The program that runs the code, its option and the code; none unless it parses as that language and not as PHP,
	// and none when php takes too long to say.
	static Strings forCode(const std::string& code);
	// Why code that is a command line does not run, with the call that runs it in the base, or why there is none; '' for
	// any other, whose syntax error PHP reports itself.
	static std::string commandLineProblem(const std::string& code, const std::string& base);
	// What is said of a command that ran as ft_exec's, with ft_test's call when it runs a test suite.
	static std::string note(const Strings& command);
};
