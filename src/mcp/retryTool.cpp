#include "stepTools.h"

#include "callCancel.h"
#include "cappedRun.h"
#include "fail.h"
#include "givenValue.h"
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

	// The step with its timeout cut to the seconds left.
	Json withinBudget(Json step, const mcpTool& tool, double left) {
		if(!tool.takes("timeout")) return step;
		const double budget = std::max(1.0, std::ceil(left));
		if(givenValue::real(step, "timeout", usualTimeoutOf(tool)) > budget) step["timeout"] = static_cast<long long>(budget);
		return step;
	}

	bool hasSucceeded(const std::string& tool, const ftResult& result, const std::string& pattern) {
		if(pattern.empty()) return toolStep::statusOf(tool, result) == toolStep::status::ok;
		if(regex::matches(pattern, toolStep::outputOf(tool, cappedRun::uncut(result)))) return true;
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

	// The last attempt's result under the sentence; a one-line output the sentence already quotes is not shown twice.
	ftResult underSentence(const std::string& sentence, const ftResult& last, const std::string& output) {
		ftResult result;
		result.verdict = sentence;
		const std::string shown = text::trim(output);
		const bool isQuoted = text::endsWith(sentence, ": " + shown);
		if(!shown.empty() && !isQuoted) result.body = toolStep::excerpt(shown, SHOWN_LINES);
		result.data = last.data;
		result.files = last.files.value_or(Strings());
		return result;
	}

	// "4.0s; the last attempt was run 5 in this session", or the time alone when the session ran the program first here.
	std::string tookWords(double seconds, long long attempt, const ftResult& last) {
		const std::string took = duration::measured(seconds);
		if(last.sessionRun <= attempt) return took;
		return took + "; the last attempt was run " + std::to_string(last.sessionRun) + " in this session";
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
	const double started = wallClock::preciseNow();
	const double deadline = started + givenValue::real(arguments, "timeout", DEFAULT_TIMEOUT);
	const long long mostAttempts = givenValue::integer(arguments, "attempts", 0);
	double wait = std::max(SHORTEST_INTERVAL, givenValue::real(arguments, "interval", DEFAULT_INTERVAL));
	const double longestWait = std::max(wait, LONGEST_WAIT);
	Strings failures;
	for(long long attempt = 1; true; attempt++) {
		const ftResult last = step.outcome(withinBudget(checked, step.toolOf(checked), deadline - wallClock::preciseNow()),
			base);
		const bool isDone = hasSucceeded(tool, last, pattern);
		const double now = wallClock::preciseNow();
		callCancel::stopIfAsked();
		if(isDone || now >= deadline || attempt == mostAttempts) {
			const std::string took = tookWords(now - started, attempt, last);
			std::string sentence = "succeeded on attempt " + std::to_string(attempt) + " after " + took;
			if(!isDone) sentence = gaveUpSentence(attempt, took, gaveWords(tool, last), pattern);
			ftResult result = underSentence(sentence, last, toolStep::outputOf(tool, last));
			result.body = bodyAfter(failures, result.body);
			result.notes = step.notesOn(checked);
			return result;
		}
		failures.push_back(said(tool, last));
		callCancel::sleep(std::min(wait, deadline - now));
		wait = std::min(wait * 2, longestWait);
	}
}
