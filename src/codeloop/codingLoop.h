#pragma once
#include "claudeSession.h"
#include "loopCall.h"
#include "ownTests.h"
#include "transcript.h"

#include <string>

// The policy between the turns: a turn that ends while the tests fail is followed by one that begins with what failed,
// until they pass, the budget is used up or the model has been asked as often as it may be.
class codingLoop {
public:
	struct verdict {
		bool isDone = false;
		// "done, and the tests pass", "not done: the budget of $2.00 is used up"
		std::string words;
		int turns = 0;
		double spent = 0;
		// Whether the last turn is in that.
		bool isWholePrice = false;
	};

	// All four have to outlive it.
	codingLoop(const loopCall& call, claudeSession& session, ownTests& tests, transcript& log);
	verdict run();

private:
	const loopCall& call;
	claudeSession& session;
	ownTests& tests;
	transcript& log;
	verdict result;

	// Each answers with whether the run goes on.
	bool goesOnAfter(const claudeTurn& turn);
	bool goesOnAfter(const ownTests::outcome& outcome);
	void finish(bool isDone, const std::string& words);
	bool isLastTurn() const { return result.turns >= call.turns; }
	void sayTurn(const claudeTurn& turn, double spentBefore) const;
};
