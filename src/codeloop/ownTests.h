#pragma once
#include "loopCall.h"

#include <string>

// The project's own tests, run between two turns in a process of their own, in the sandbox when there is one.
class ownTests {
public:
	enum class state {
		// The project has none.
		none,
		passed,
		failed,
		// This program was asked to end.
		brokenOff,
	};
	struct outcome {
		ownTests::state state;
		// What the model reads of them.
		std::string text;
	};

	// The call has to outlive it; the folder is for temporary files. Fails for tests that cannot be run as the call
	// gives them, before a model has cost anything.
	ownTests(const loopCall& call, const std::string& temporary);
	// Tests that were there once must stay: without them nothing would hold the model to its task.
	outcome run();

private:
	const loopCall& call;
	std::string temporary;
	bool wereThere;

	outcome runApart() const;
};
