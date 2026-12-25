#pragma once
#include "testCase.h"

#include <string>

// What a command prints under --records: one JSON object, whose output is exactly the text it prints anyway and whose
// data is what a later ft_pipe step reads, one record per line, tab-separated raw values, with no header, total, cap
// note or advisory in it.
struct recordedCall {
	int exit = -1;
	std::string verdict;
	std::string output;
	std::string data;
	Strings notes;
	Strings files;
	// Whether output is the text the same call prints without --records; only besideText() looks.
	bool isSameText = false;
	// What was printed, for the detail of a check.
	std::string printed;

	static recordedCall of(const testCase& test, const Strings& arguments, const programOptions& options = {});
	static recordedCall besideText(const testCase& test, const Strings& arguments, const programOptions& options = {});
};
