#include "stepTools.h"

#include "callCancel.h"
#include "cappedRun.h"
#include "fail.h"
#include "givenValue.h"
#include "numbers.h"
#include "outputFilter.h"
#include "regex.h"
#include "regexTools.h"
#include "wallClock.h"
#include "wording.h"

#include <algorithm>
#include <cmath>

namespace {
	constexpr double DEFAULT_TIMEOUT = 60;
	constexpr double DEFAULT_INTERVAL = 2;
	constexpr double SHORTEST_INTERVAL = 0.05;
	// The backoff doubles the wait up to this, or up to interval when that is longer.
	constexpr double LONGEST_WAIT = 10;
	// "Seconds (default 300)", "Seconds (15, max 120)": what a tool's timeout is when a call names none.
	const std::string USUAL_TIMEOUT = "~\\((?:default )?([\\d.]+)~";
	constexpr std::size_t SHOWN_LINES = 40;
	// The lines shown of what a failed attempt before the last printed, and the rows of such attempts.
	constexpr std::size_t FAILURE_LINES = 5;
	constexpr std::size_t FAILURE_ROWS = 10;

	// The PCRE until_pattern, delimited, or '' when success is exit 0.
	std::string patternIn(const Json& arguments) {
		const std::string bare = givenValue::text(arguments, "until_pattern");
		if(bare.empty()) return "";
		if(!regexTools::problem(bare).empty()) fail("until_pattern is not a valid PCRE: " + bare);
		return regexTools::delimit(bare);
	}

	// The seconds a tool allows a call that names no timeout, as the tool itself says them; 0 for one that takes none.
	double usualTimeoutOf(const mcpTool& tool) {
		const std::optional<regex::match> stated =
			regex::first(USUAL_TIMEOUT, tool.parameters()["timeout"]["description"].text());
		if(!stated) return 0;
		return text::toReal((*stated)[1]);
	}

	// The step as one attempt runs it.
	struct attemptCall {
		Json step;
		// The seconds the step allows, and those left to it when they are fewer; 0 when its timeout was not cut.
		double allowed = 0;
		double left = 0;
	};

	// The step with its timeout cut to the seconds left.
	attemptCall withinBudget(const Json& step, const mcpTool& tool, double left) {
		attemptCall call = {step};
		if(!tool.takes("timeout")) return call;
		const double budget = std::max(1.0, std::ceil(left));
		call.allowed = givenValue::real(step, "timeout", usualTimeoutOf(tool));
		if(call.allowed <= budget) return call;
		call.left = budget;
		call.step["timeout"] = static_cast<long long>(budget);
		return call;
	}

	void addTexts(Strings& texts, const Json& value) {
		if(value.isText() && !value.text().empty()) texts.push_back(value.text());
		for(const Json& inner : value.items()) addTexts(texts, inner);
		for(const auto& [name, inner] : value.fields()) addTexts(texts, inner);
	}

	// Every text in the step's arguments and its base, the longest first, as a short one may be a part of a longer one.
	Strings textsOf(Json step, const std::string& base) {
		step.fields().erase("tool");
		Strings texts;
		addTexts(texts, step);
		if(!base.empty()) texts.push_back(base);
		std::ranges::stable_sort(texts, std::ranges::greater(), &std::string::size);
		return texts;
	}

	// Whether the place between two bytes is inside a word.
	bool splitsWord(const std::string& words, std::size_t place) {
		if(place == 0 || place >= words.size()) return false;
		return text::isWordByte(words[place - 1]) && text::isWordByte(words[place]);
	}

	// The words less a text wherever it is no part of a longer word, so that a search for "a" leaves "match" whole.
	std::string without(const std::string& given, const std::string& words) {
		std::string rest;
		std::size_t start = 0;
		std::size_t found = words.find(given);
		while(found != text::npos) {
			const std::size_t end = found + given.size();
			if(splitsWord(words, found) || splitsWord(words, end)) {
				found = words.find(given, found + 1);
				continue;
			}
			rest += words.substr(start, found - start);
			start = end;
			found = words.find(given, end);
		}
		return rest + words.substr(start);
	}

	// What until_pattern is matched against: the output, less the step's own texts where the tool only says that it found
	// nothing or why it did not run. "no match for ready" is no sign of ready.
	std::string judgedOutput(const std::string& tool, ftResult result, const Strings& given) {
		const bool isRefusal = result.exit == FT_ERROR && result.verdict.empty();
		std::vector<std::string*> sentences;
		if(result.noResult) {
			sentences.push_back(&result.verdict);
			for(std::string& note : result.notes) sentences.push_back(&note);
		} else if(isRefusal) {
			sentences.push_back(&result.body);
		}
		for(std::string* sentence : sentences) {
			for(const std::string& text : given) *sentence = without(text, *sentence);
		}
		return toolStep::outputOf(tool, result);
	}

	bool hasSucceeded(const std::string& tool, const ftResult& result, const std::string& pattern,
		const std::string& judged) {
		if(pattern.empty()) return toolStep::statusOf(tool, result) == toolStep::status::ok;
		if(regex::matches(pattern, judged)) return true;
		if(!regex::lastFailed()) return false;
		fail("until_pattern " + pattern + " needs too much backtracking on the step's output, so whether it matches "
			"cannot be said; write it without one repeat inside another");
	}

	// "exit 75: no slot free"
	std::string gaveWords(const std::string& tool, const ftResult& result) {
		return toolStep::statusWord(tool, result) + ": " + toolStep::oneLine(tool, result);
	}

	// What a failed attempt said, its further lines indented below.
	std::string said(const std::string& tool, const ftResult& result) {
		Strings further;
		for(const std::string& line : textLines::filled(textLines::of(toolStep::outputOf(tool, result)))) {
			further.push_back("  " + utf8Text::clipped(text::trim(line), toolStep::LINE_CLIP));
		}
		const std::string words = gaveWords(tool, result);
		if(further.size() < 2) return words;
		further.erase(further.begin());
		return words + "\n" + toolStep::excerpt(text::join("\n", further), FAILURE_LINES - 1);
	}

	// "attempt 1: exit 1: refused", then "attempts 2-4: exit 75: busy" for several in a row that said the same.
	Strings failureRows(const Strings& failures) {
		Strings rows;
		const std::size_t count = failures.size();
		std::size_t first = 1;
		for(std::size_t attempt = 1; attempt <= count; attempt++) {
			const std::string& words = failures[attempt - 1];
			if(attempt < count && failures[attempt] == words) continue;
			std::string label = "attempt " + std::to_string(attempt);
			if(first < attempt) label = "attempts " + std::to_string(first) + "-" + std::to_string(attempt);
			rows.push_back(label + ": " + words);
			first = attempt + 1;
		}
		return rows;
	}

	// What the attempts before the last said, above the last one's output.
	std::string bodyAfter(const Strings& failures, const std::string& body) {
		if(failures.empty()) return body;
		Strings rows = failureRows(failures);
		if(rows.size() > FAILURE_ROWS) {
			const std::size_t earlier = rows.size() - FAILURE_ROWS;
			rows.erase(rows.begin(), rows.begin() + static_cast<std::ptrdiff_t>(earlier));
			rows.insert(rows.begin(), "… " + std::to_string(earlier) + " more before these");
		}
		if(!body.empty()) rows.push_back("the last attempt's output:\n" + body);
		return text::join("\n", rows);
	}

	// The first lines of the last output, or the first bytes where these lines are too long.
	std::string startOf(const std::string& output) {
		const std::string lines = toolStep::excerpt(output, SHOWN_LINES);
		if(lines.size() <= cappedRun::OUTPUT_LIMIT) return lines;
		const std::size_t end = utf8Text::charStart(output, cappedRun::OUTPUT_LIMIT);
		return output.substr(0, end) + "\n… " + quantity::of(output.size() - end, "more byte", "more bytes");
	}

	// Takes the notes that tell of missing output out of a result. ft_retry shows only the start of what the step
	// answered, so it is the step that a filter has to be on.
	Strings takenLossNotes(ftResult& result) {
		Strings taken;
		for(const std::string& note : result.notes) {
			if(!outputFilter::tellsOfMissing(note)) continue;
			taken.push_back(text::replace("a filter on this call", "a filter on the step", note));
		}
		std::erase_if(result.notes, outputFilter::tellsOfMissing);
		return taken;
	}

	// The last attempt's result under the sentence; a one-line output the sentence already quotes is not shown twice.
	ftResult underSentence(const std::string& sentence, const std::string& tool, ftResult last) {
		ftResult result;
		result.verdict = sentence;
		result.notes = takenLossNotes(last);
		const std::string shown = text::trim(toolStep::outputOf(tool, last));
		const bool isQuoted = text::endsWith(sentence, ": " + shown);
		if(!shown.empty() && !isQuoted) result.body = startOf(shown);
		result.data = last.data;
		result.files = last.files;
		result.folders = last.folders;
		result.lostBytes = last.lostBytes;
		result.errorsLost = last.errorsLost;
		result.ranIn = last.ranIn;
		return result;
	}

	// "4.0s; the last attempt was run 5 in this session", or the time alone when the session ran the program first here.
	std::string tookWords(double seconds, long long attempt, const ftResult& last) {
		const std::string took = duration::measured(seconds);
		if(last.sessionRun <= attempt) return took;
		return took + "; the last attempt was run " + std::to_string(last.sessionRun) + " in this session";
	}

	// "; ft_retry's own timeout left the last attempt 1 of its step's 30 seconds" when the attempt took all that was left
	// to it, '' otherwise. What stopped it names the timeout it was given, which is not the one its step asks for.
	std::string cutWords(const attemptCall& call, double seconds) {
		if(call.left == 0 || seconds < call.left) return "";
		return "; ft_retry's own timeout left the last attempt " + numbers::shown(call.left) + " of its step's "
			+ numbers::shown(call.allowed) + " seconds";
	}

	// Why a pattern that would match a line of the output did not match the output, '' for any other.
	std::string lineNote(const std::string& bare, const std::string& judged) {
		if(bare.empty() || !regex::matches(regexTools::delimit(bare, "m"), judged)) return "";
		return "until_pattern would match a line of the last output: ^ and $ stand for the ends of the whole output, and "
			"(?m) at its start makes them those of a line";
	}

	// "gave up after 10 attempts (30.0s): exit 1: connection refused"
	std::string gaveUpSentence(long long attempts, const std::string& took, const std::string& gave,
		const std::string& pattern) {
		std::string sentence = "gave up after " + quantity::of(attempts, "attempt", "attempts") + " (" + took + "): ";
		if(!pattern.empty()) sentence += "until_pattern " + pattern + " never matched; the last attempt gave ";
		return sentence + gave;
	}
}

ftResult retryTool::run(const Json& arguments) const {
	const Json checked = step.checked("step", arguments["step"]);
	const std::string base = givenValue::base(arguments);
	std::string problem = step.problemOf(checked);
	if(problem.empty()) problem = step.refusalOf(checked, base);
	if(!problem.empty()) fail("step: " + problem + ", so nothing ran");
	const std::string tool = checked["tool"].text();
	const std::string pattern = patternIn(arguments);
	const Strings given = textsOf(checked, base);
	const double started = wallClock::preciseNow();
	const double deadline = started + givenValue::real(arguments, "timeout", DEFAULT_TIMEOUT);
	const long long mostAttempts = givenValue::integer(arguments, "attempts", 0);
	double wait = std::max(SHORTEST_INTERVAL, givenValue::real(arguments, "interval", DEFAULT_INTERVAL));
	const double longestWait = std::max(wait, LONGEST_WAIT);
	Strings failures;
	for(long long attempt = 1; true; attempt++) {
		const double begun = wallClock::preciseNow();
		const attemptCall call = withinBudget(checked, step.toolOf(checked), deadline - begun);
		const ftResult last = cappedRun::uncut(step.outcome(call.step, base));
		std::string judged;
		if(!pattern.empty()) judged = judgedOutput(tool, last, given);
		const bool isDone = hasSucceeded(tool, last, pattern, judged);
		const double now = wallClock::preciseNow();
		callCancel::stopIfAsked();
		if(isDone || now >= deadline || attempt == mostAttempts) {
			const std::string took = tookWords(now - started, attempt, last);
			std::string sentence = "succeeded on attempt " + std::to_string(attempt) + " after " + took;
			std::string missedLine;
			if(!isDone) {
				sentence = gaveUpSentence(attempt, took + cutWords(call, now - begun), gaveWords(tool, last), pattern);
				missedLine = lineNote(givenValue::text(arguments, "until_pattern"), judged);
			}
			ftResult result = underSentence(sentence, tool, last);
			result.body = bodyAfter(failures, result.body);
			const Strings readings = step.notesOn(checked);
			result.notes.insert(result.notes.begin(), readings.begin(), readings.end());
			if(!missedLine.empty()) result.notes.push_back(missedLine);
			return result;
		}
		failures.push_back(said(tool, last));
		callCancel::sleep(std::min(wait, deadline - now));
		wait = std::min(wait * 2, longestWait);
	}
}
