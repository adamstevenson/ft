#pragma once
#include "ftResult.h"

#include <string>

// The numbered lines of an answer in which most blocks are alike, such as classes with the same methods: their lines
// once, for each block the words in which it differs, and every other block whole. Nothing is left out, so the odd one
// is found without reading the rest.
class alikeBlocks {
public:
	// For ft_grep and ft_show. Only what is shown changes: a step that reads the result gets its data as they are.
	static void foldIn(ftResult& result, const std::string& stepName);
	// Says once in a reply with folded blocks how to get their lines as they are.
	static void explainIn(ftResult& result);
	// The body itself where folding would save little, or where its lines are tagged as anchors for an edit.
	static std::string folded(const std::string& body);
};
