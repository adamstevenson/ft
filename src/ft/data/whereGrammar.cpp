#include "whereGrammar.h"

#include "conditionText.h"
#include "decimalOrder.h"
#include "fail.h"
#include "patternLimit.h"
#include "regex.h"
#include "regexTools.h"
#include "wording.h"
#include "writtenNumber.h"

#include <algorithm>
#include <cmath>

namespace {
	using joiner = conditionText::joiner;

	const Strings BOUNDS = {">", "<", ">=", "<="};

	bool areConditions(const Strings& pieces, const whereGrammar::nameTest& isName) {
		return !pieces.empty() && std::all_of(pieces.begin(), pieces.end(), [&](const std::string& piece) {
			const std::string name = whereGrammar::nameIn(piece);
			return !name.empty() && isName(name);
		});
	}

	void refuseEither(const std::string& line) {
		const Strings parts = conditionText(line).pieces(joiner::EITHER);
		if(parts.size() < 2 || !areConditions(parts, whereGrammar::anyName)) return;
		fail("'" + line + "' asks for either condition, and where keeps only what meets every one; make one call"
			" per condition, or match one name's values with name~^(a|b)$");
	}

	void refuseInnerCondition(const std::string& piece, const whereGrammar::nameTest& isName) {
		Strings names = conditionText(piece).innerNames();
		const std::string ownName = whereGrammar::nameIn(piece);
		// The name of "first name=Ann" is itself one that stands after a blank.
		const bool isOwnTail = !names.empty() && ownName.ends_with(" " + names[0]);
		if(isOwnTail && isName(ownName)) names.erase(names.begin());
		const auto second = std::find_if(names.begin(), names.end(), isName);
		if(second == names.end()) return;
		fail("cannot read '" + piece + "': " + *second + " in it reads as a second condition; write "
			+ whereGrammar::SYNTAX + ", and quote a value that holds a space");
	}

	// A comma or "and" joins two conditions only when each piece is one, so "note=a, b" keeps its comma.
	Strings joined(const std::string& piece, const whereGrammar::nameTest& isName) {
		const Strings parts = conditionText(piece).pieces(joiner::COMMA_OR_AND);
		if(parts.size() > 1 && areConditions(parts, isName)) return parts;
		const Strings words = conditionText(piece).pieces(joiner::BLANKS);
		if(words.size() > 1 && areConditions(words, whereGrammar::anyName)) return words;
		refuseInnerCondition(piece, isName);
		return {piece};
	}

	whereGrammar::outcome outcomeOf(bool holds) {
		if(holds) return whereGrammar::outcome::HOLDS;
		return whereGrammar::outcome::FAILS;
	}
}

Strings whereGrammar::conditionsIn(const std::string& line, const nameTest& isName) {
	refuseEither(line);
	Strings conditions;
	for(const std::string& piece : conditionText(line).pieces(joiner::AND_SIGN)) {
		for(const std::string& condition : joined(piece, isName)) conditions.push_back(condition);
	}
	return conditions;
}

bool whereGrammar::anyName(const std::string&) {
	return true;
}

std::string whereGrammar::nameIn(const std::string& text) {
	const std::optional<conditionText::parts> parts = conditionText::partsOf(text);
	if(!parts) return "";
	return parts->name;
}

whereGrammar::condition whereGrammar::parsed(const std::string& text, const std::string& nameWord) {
	const std::optional<conditionText::parts> parts = conditionText::partsOf(text);
	if(!parts) fail("cannot read the condition '" + text + "'; write " + text::replace("name", nameWord, SYNTAX));
	condition read{parts->name, parts->op, conditionText::unquoted(parts->value), std::nullopt};
	if(read.op == "~" || read.op == "!~") {
		read.value = regexTools::delimit(read.value);
		return read;
	}
	const writtenNumber::reading number = writtenNumber::of(read.value);
	if(number.isNumber()) read.number = number.value;
	if(text::isOneOf(read.op, BOUNDS) && !read.number) {
		fail("'" + text + "' compares with " + read.op + ", which needs a number");
	}
	return read;
}

whereGrammar::outcome whereGrammar::judged(std::string_view cell, const condition& condition) {
	if(condition.op == "=") return outcomeOf(cell == condition.value);
	if(condition.op == "!=") return outcomeOf(cell != condition.value);
	if(condition.op == "~" || condition.op == "!~") {
		const bool matches = regex::matches(condition.value, cell);
		if(regex::lastFailed()) return outcome::UNCHECKED;
		return outcomeOf(matches == (condition.op == "~"));
	}
	if(cell.empty()) return outcome::FAILS;
	const writtenNumber::reading read = writtenNumber::of(cell);
	if(!read.isNumber()) return outcome::NOT_A_NUMBER;
	if(read.value != *condition.number) return outcomeOf(compares(read.value, condition.op, *condition.number));
	// Two numbers may differ only in digits that a double does not hold.
	return outcomeOf(compares(decimalOrder::of(cell, condition.value), condition.op, 0));
}

bool whereGrammar::compares(double actual, const std::string& op, double bound) {
	if(op == "=") return actual == bound;
	if(op == "!=") return actual != bound;
	if(op == ">") return actual > bound;
	if(op == "<") return actual < bound;
	if(op == ">=") return actual >= bound;
	return actual <= bound;
}

bool whereGrammar::isSameNumber(std::string_view cell, const condition& condition) {
	if(!condition.number || cell == condition.value) return false;
	// Two larger numbers that are told apart may read as one.
	if(std::fabs(*condition.number) >= writtenNumber::WHOLE_TO) return false;
	// However a number is written, it begins with the same digit other than 0, which tells most cells apart at once.
	const auto leadingDigit = [](std::string_view text) {
		return text.substr(std::min(text.find_first_of("123456789"), text.size())).substr(0, 1);
	};
	if(leadingDigit(cell) != leadingDigit(condition.value)) return false;
	const writtenNumber::reading read = writtenNumber::of(cell);
	return read.isNumber() && read.value == *condition.number;
}

bool notedCells::passes(std::string_view cell, const whereGrammar::condition& condition) {
	const whereGrammar::outcome outcome = whereGrammar::judged(cell, condition);
	if(outcome == whereGrammar::outcome::NOT_A_NUMBER) texts++;
	if(outcome == whereGrammar::outcome::UNCHECKED) unchecked++;
	const bool looksAtText = condition.op == "=" || condition.op == "!=";
	if(looksAtText && whereGrammar::isSameNumber(cell, condition)) {
		if(sameNumbers == 0) sameNumber = cell;
		sameNumbers++;
	}
	return outcome == whereGrammar::outcome::HOLDS;
}

Strings notedCells::words(const std::string& text, const whereGrammar::condition& condition, const std::string& one,
	const std::string& many) const {
	Strings each;
	if(texts > 0) {
		each.push_back(text + ": " + quantity::of(texts, one + " is not a number", many + " are not numbers")
			+ ", so it does not hold there");
	}
	if(unchecked > 0) each.push_back(text + ": " + patternLimit::words(unchecked, one, many));
	if(sameNumbers > 0) each.push_back(text + ": " + sameNumberWords(condition, one, many));
	return each;
}

std::string notedCells::sameNumberWords(const whereGrammar::condition& condition, const std::string& one,
	const std::string& many) const {
	const std::string held = quantity::of(sameNumbers, one + " holds", many + " hold")
		+ " the same number written otherwise (" + sameNumber + "), ";
	if(condition.op == "!=") return held + "which != keeps, as it compares the text";
	return held + "which = leaves out, as it compares the text; " + condition.name + ">=" + condition.value + " && "
		+ condition.name + "<=" + condition.value + " compares the number";
}
