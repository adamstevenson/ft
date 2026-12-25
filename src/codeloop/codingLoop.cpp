#include "codingLoop.h"

#include "process.h"
#include "wording.h"

namespace {
	std::string dollars(double amount) {
		return text::format("$%.2f", amount);
	}

	// Shown at once, since the next turn may take minutes.
	void say(const std::string& line) {
		console::out(line + "\n");
		console::flush();
	}

	std::string reminder(const std::string& failures) {
		return "The tests do not pass:\n" + failures
			+ "\nThe task is not complete until they do. Continue, then answer.";
	}
}

codingLoop::codingLoop(const loopCall& call, claudeSession& session, ownTests& tests, transcript& log)
	: call(call), session(session), tests(tests), log(log) {}

codingLoop::verdict codingLoop::run() {
	std::string message = call.task;
	while(true) {
		result.turns++;
		const claudeTurn turn = session.ask(message);
		sayTurn(turn, result.spent);
		result.spent = turn.spent;
		result.isWholePrice = turn.hasPrice;
		if(!goesOnAfter(turn)) break;
		const ownTests::outcome outcome = tests.run();
		if(!goesOnAfter(outcome)) break;
		message = reminder(outcome.text);
	}
	log.addOwn("end", Json::object({{"done", result.isDone}, {"words", result.words}, {"turns", result.turns},
		{"spent", result.spent}}));
	return result;
}

bool codingLoop::goesOnAfter(const claudeTurn& turn) {
	if(!turn.answer.empty()) say(text::trimRight(turn.answer));
	switch(turn.came) {
		case claudeTurn::to::answered:
			return true;
		case claudeTurn::to::overBudget:
			finish(false, "not done: the budget of " + dollars(call.budget) + " is used up");
			break;
		case claudeTurn::to::brokenOff:
			finish(false, "broken off");
			break;
		case claudeTurn::to::failed:
			finish(false, "not done: " + turn.problem);
	}
	return false;
}

bool codingLoop::goesOnAfter(const ownTests::outcome& outcome) {
	const bool havePassed = outcome.state == ownTests::state::passed;
	if(havePassed || outcome.state == ownTests::state::failed) {
		log.addOwn("tests", Json::object({{"passed", havePassed}, {"text", outcome.text}}));
	}
	switch(outcome.state) {
		case ownTests::state::none:
			finish(true, "done; the project has no " + call.check + ", so nothing was tested");
			return false;
		case ownTests::state::passed:
			finish(true, "done, and the tests pass");
			return false;
		case ownTests::state::brokenOff:
			finish(false, "broken off");
			return false;
		case ownTests::state::failed:
			break;
	}
	say("the tests fail: " + outcome.text);
	if(result.spent >= call.budget) {
		finish(false, "not done: the tests fail, and the budget of " + dollars(call.budget) + " is used up");
	} else if(isLastTurn()) {
		finish(false, "not done: the tests still fail, and no turn is left");
	} else {
		return true;
	}
	return false;
}

void codingLoop::finish(bool isDone, const std::string& words) {
	result.isDone = isDone;
	result.words = words;
}

void codingLoop::sayTurn(const claudeTurn& turn, double spentBefore) const {
	say("turn " + std::to_string(result.turns) + " of " + std::to_string(call.turns) + ": "
		+ quantity::of(turn.calls, "tool call", "tool calls") + ", " + quantity::of(turn.edits, "edit", "edits") + ", "
		+ dollars(turn.spent - spentBefore));
}
