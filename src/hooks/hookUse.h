#pragma once
#include "text.h"

#include <string>

class bashReading;
struct shellCall;

// What a command of Claude Code's settings has to do with some hooks, which are known by words it runs one after the
// other: "ft-hook ftGuard", or " hook autoCheck" with a blank where any program may stand.
class hookUse {
public:
	static hookUse of(const std::string& command, const Strings& known);

	bool runsOne = false;
	// It does other work as well, or somebody would have to be bash to tell.
	bool doesMore = false;
	// The call that runs the first of them, from its program on, as in {"/x/leanft", "hook", "autoCheck", "tests.php"}.
	Strings words;
	// The program of each that it runs, as it is written there.
	Strings programs;

private:
	int textsRead = 0;

	void read(const std::string& command, const Strings& known);
	void note(const bashReading& reading, const shellCall& call, const Strings& known);
};

// The program that the command of a hook calls, as the shell that runs it finds it.
namespace calledProgram {
	// The program, when there is none at that place; '' when there is one, or when nobody can tell.
	std::string missing(const std::string& written);
	// Whether it is the program of an installation: the first of these paths, a link that leads there, or one of the
	// others, which are more names of that program. A program that is gone or is named otherwise belongs to no other
	// installation either, so it counts too; one nobody can tell the place of does not.
	bool isOf(const std::string& written, const Strings& paths);
}
