#include "accessLogConditions.h"

#include "conditionText.h"
#include "regex.h"
#include "whereGrammar.h"
#include "writtenNumber.h"

#include <algorithm>

namespace {
	using joiner = conditionText::joiner;

	const std::string STATUS_MASK = "~^[0-9x]{3}$~i";
	// What a text value may not hold, so that a PCRE such as path=/a(b|c) stays one.
	const std::string METACHARACTERS = "~[\\\\^$|()\\[\\]{}+*]~";
	// The same in a whole text, where a prefix ends at a blank or a comma.
	const std::string PCRE_ONLY = "~[\\\\^$|()\\[\\]{}+]|\\*(?![\\s,]|$)~";
	// What follows the comma of a number such as 1,000, at the start of a piece.
	const std::string THOUSANDS = "~^(\\d{3}(?:\\.\\d+)?)(?:\\s+|$)~";
	const std::string GRAMMAR = "write status>=500, status=5xx, bytes>1k, duration>=100 (milliseconds) or path=/api/*, "
		"several joined by a comma, && or and; in round brackets the text is a PCRE";

	bool isLogField(const std::string& name) {
		return accessLogLine::placeOf(name) != accessLogFields::FIELD_COUNT;
	}

	bool areConditions(const Strings& pieces) {
		return std::all_of(pieces.begin(), pieces.end(),
			[](const std::string& piece) { return isLogField(whereGrammar::nameIn(piece)); });
	}

	// Moves the thousands at the start of a piece back to the condition whose number the split at commas cut there. The
	// three digits of a status have none.
	void giveBackThousands(std::string& condition, std::string& piece) {
		const std::optional<conditionText::parts> parts = conditionText::partsOf(condition);
		if(!parts || (parts->name != "bytes" && parts->name != "duration")) return;
		const std::optional<regex::match> thousands = regex::first(THOUSANDS, piece);
		if(!thousands) return;
		const std::string rest = "," + (*thousands)[1];
		if(writtenNumber::of(parts->value + rest).how != writtenNumber::form::GROUPED) return;
		condition += rest;
		piece.erase(0, thousands->length());
	}

	// Whether what follows a comma belongs to the value before it, as in path=/a,b: that is one of a text field, and no
	// other condition starts there.
	bool goesOn(const std::string& before, const std::string& piece) {
		if(isLogField(whereGrammar::nameIn(piece))) return false;
		const Strings words = conditionText(before).pieces(joiner::BLANKS);
		for(auto word = words.rbegin(); word != words.rend(); ++word) {
			const std::string name = whereGrammar::nameIn(*word);
			if(isLogField(name)) return !text::isOneOf(name, accessLogLine::NUMERIC_FIELDS);
		}
		return false;
	}

	Strings splitAtCommas(const std::string& text) {
		Strings pieces;
		std::string commas;
		for(std::string piece : conditionText(text).allPieces(joiner::COMMA)) {
			commas += ",";
			if(!pieces.empty()) giveBackThousands(pieces.back(), piece);
			if(piece.empty()) continue;
			if(!pieces.empty() && goesOn(pieces.back(), piece)) {
				pieces.back() += commas + piece;
			} else {
				pieces.push_back(piece);
			}
			commas.clear();
		}
		return pieces;
	}

	// Split at the joiners, and at blanks when every word between two of them is a condition: agent=foo bar is one.
	Strings piecesOf(const std::string& text) {
		Strings joined;
		for(const std::string& part : conditionText(text).pieces(joiner::SPACED)) {
			const Strings pieces = splitAtCommas(part);
			joined.insert(joined.end(), pieces.begin(), pieces.end());
		}
		Strings pieces;
		for(const std::string& piece : joined) {
			const Strings words = conditionText(piece).pieces(joiner::BLANKS);
			if(areConditions(words)) {
				pieces.insert(pieces.end(), words.begin(), words.end());
			} else {
				pieces.push_back(piece);
			}
		}
		return pieces;
	}

	bool asksForEither(const std::string& text) {
		const Strings parts = conditionText(text).pieces(joiner::EITHER);
		return parts.size() > 1 && areConditions(parts);
	}
}

accessLogConditions accessLogConditions::of(const std::string& text, bool foldsCase) {
	accessLogConditions read;
	read.conditions = conditionsOf(piecesOf(text), foldsCase);
	return read;
}

// A condition for each piece; none when a piece is no condition.
std::vector<accessLogConditions::condition> accessLogConditions::conditionsOf(const Strings& pieces, bool foldsCase) {
	std::vector<condition> conditions;
	for(const std::string& piece : pieces) {
		condition read;
		if(!readCondition(piece, foldsCase, read)) return {};
		conditions.push_back(read);
	}
	return conditions;
}

std::string accessLogConditions::problemIn(const std::string& text) {
	if(asksForEither(text)) {
		return "'" + text + "' asks for either condition, and a where keeps only what meets every one; make one call"
			" per condition";
	}
	const std::optional<conditionText::parts> parts = conditionText::partsOf(text);
	if(!parts || !isLogField(parts->name) || of(text, false).given()) return "";
	const bool isMatch = parts->op == "~" || parts->op == "!~";
	if(!isMatch && regex::matches(PCRE_ONLY, text)) return "";
	return "cannot read '" + text + "' as conditions on access-log fields; " + GRAMMAR;
}

bool accessLogConditions::holdFor(const accessLogFields& fields) const {
	return std::all_of(conditions.begin(), conditions.end(),
		[&](const condition& condition) { return holds(fields, condition); });
}

// False when the piece is no condition, as from the two below.
bool accessLogConditions::readCondition(const std::string& piece, bool foldsCase, condition& read) {
	const std::optional<conditionText::parts> parts = conditionText::partsOf(piece);
	if(!parts || parts->op == "~" || parts->op == "!~") return false;
	read.field = accessLogLine::placeOf(parts->name);
	read.op = parts->op;
	if(read.field == accessLogFields::FIELD_COUNT) return false;
	const Strings inner = conditionText(piece).innerNames();
	if(std::any_of(inner.begin(), inner.end(), isLogField)) return false;
	const std::string value = conditionText::unquoted(parts->value);
	if(text::isOneOf(parts->name, accessLogLine::NUMERIC_FIELDS)) return readNumeric(value, read);
	return readText(value, foldsCase, read);
}

bool accessLogConditions::readNumeric(const std::string& value, condition& read) {
	// 200,500 is meant as two statuses.
	if(read.field == accessLogFields::STATUS && text::contains(value, ",")) return false;
	const writtenNumber::reading number = writtenNumber::of(value);
	if(number.isNumber()) {
		read.number = number.value;
		return true;
	}
	const bool isEquality = read.op == "=" || read.op == "!=";
	if(read.field != accessLogFields::STATUS || !isEquality || !regex::matches(STATUS_MASK, value)) return false;
	read.pattern = "~^" + text::replace("x", "\\d", text::lower(value)) + "$~";
	return true;
}

bool accessLogConditions::readText(std::string value, bool foldsCase, condition& read) {
	if(read.op != "=" && read.op != "!=") return false;
	const bool isPrefix = value.ends_with('*');
	if(isPrefix) value.pop_back();
	if(value.empty() || regex::matches(METACHARACTERS, value)) return false;
	read.pattern = "~^" + regex::quoted(value);
	if(!isPrefix) read.pattern += "$";
	read.pattern += "~";
	if(foldsCase) read.pattern += "i";
	return true;
}

// A line without the field (no duration on it) holds no condition on it.
bool accessLogConditions::holds(const accessLogFields& fields, const condition& condition) {
	if(!fields.has(condition.field)) return false;
	if(condition.pattern.empty()) {
		return whereGrammar::compares(fields.number(condition.field), condition.op, condition.number);
	}
	return regex::matches(condition.pattern, fields.texts[condition.field]) == (condition.op == "=");
}
