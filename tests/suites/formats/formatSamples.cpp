#include "formatSamples.h"

#include "regex.h"

namespace {
	// The lines an outline lists, each with the last line of its declaration when that is another one.
	std::string outlinedSpans(const std::string& output) {
		Strings spans;
		for(const regex::match& row : regex::all("~^ *(\\d+): .*?(?:  \\(lines \\d+-(\\d+)\\))?$~m", output)) {
			std::string span = row[1];
			if(row.has(2)) span += "-" + row[2];
			spans.push_back(span);
		}
		return text::join(" ", spans);
	}

	// The lines show --around reads for a pattern, or what it said.
	std::string aroundSpan(const testCase& test, const std::string& name, const std::string& pattern) {
		const programAnswer shown = test.ft({"show", "--around", pattern, name});
		const auto found = regex::first("~: lines (\\d+-\\d+) of ~", shown.output);
		if(!found) return shown.all();
		return (*found)[1];
	}
}

std::string formatSamples::definedSpan(const programAnswer& answer) {
	const auto found = regex::first("~, L(\\d+)-(\\d+)$~m", answer.output);
	if(!found) return answer.all();
	if((*found)[1] == (*found)[2]) return (*found)[1];
	return (*found)[1] + "-" + (*found)[2];
}

void formatSamples::check(testCase& test, const std::vector<sample>& samples) {
	for(const sample& each : samples) {
		test.write(each.name, each.content);
		const programAnswer outline = test.ft({"outline", each.name});
		test.check(each.name + ": outline", outlinedSpans(outline.output) == each.outline, outline.all());
		for(const auto& [wanted, span] : each.declared) {
			const programAnswer read = test.ft({"def", wanted, each.name});
			test.check(each.name + ": def " + wanted, definedSpan(read) == span, read.all());
		}
		for(const auto& [pattern, span] : each.around) {
			const std::string found = aroundSpan(test, each.name, pattern);
			test.check("show --around " + pattern + " in " + each.name, found == span, found);
		}
	}
}

void formatSamples::check(testCase& test, const std::vector<trickySample>& samples) {
	for(const trickySample& each : samples) {
		test.write(each.name, each.content);
		for(const auto& [wanted, span] : each.declared) {
			const programAnswer read = test.ft({"def", wanted, each.name});
			test.check(each.name + ": def " + wanted + " among its texts", definedSpan(read) == span, read.all());
		}
		for(const auto& [pattern, span] : each.around) {
			const std::string found = aroundSpan(test, each.name, pattern);
			test.check(each.name + ": show --around " + pattern, found == span, found);
		}
	}
}

void formatSamples::writeAll(testCase& test) {
	for(const auto* samples : {&SCRIPTS, &COMPILED, &PAGES, &DATA, &SERVERS}) {
		for(const sample& each : *samples) test.write(each.name, each.content);
	}
	for(const auto* samples : {&TRICKY_SCRIPTS, &TRICKY_COMPILED, &TRICKY_PAGES, &TRICKY_DATA, &TRICKY_SERVERS}) {
		for(const trickySample& each : *samples) test.write(each.name, each.content);
	}
}
