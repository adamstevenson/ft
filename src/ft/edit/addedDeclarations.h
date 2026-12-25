#pragma once
#include <string>

// Where an edit put each declaration it added, named by its neighbours: a method asked for between two others may
// land after the wrong one, and nothing else in the answer shows it. One renamed is not added.
class addedDeclarations {
public:
	// "added subtotal() at L27, between removeItem() and calcTotal() — ...", '' when the edit added none and for a
	// file too large to be source.
	static std::string words(const std::string& path, const std::string& original, const std::string& updated);
};
