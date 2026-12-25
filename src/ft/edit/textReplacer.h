#pragma once
#include "argParser.h"
#include "regex.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Finds a text and says what goes in its place.
class textReplacer {
public:
	// The lines a match can span; every line of the file, for a pattern whose . takes newlines.
	static constexpr std::size_t WHOLE_FILE = 0;

	using found = regex::substitution;

	explicit textReplacer(const std::string& replacement) : givenReplacement(replacement) {}
	virtual ~textReplacer() = default;

	virtual std::size_t windowLines() const = 0;
	// The text looked for, '' for a pattern.
	virtual std::string literalText() const = 0;
	// Whether a \r is looked for, which is not there to find where it ends a line.
	virtual bool seeksCarriageReturn() const = 0;
	// Whether what matches can depend on where the text it is looked for in starts, as with \A or a lookbehind.
	virtual bool seesTextStart() const = 0;
	// The matches from an offset on, in order, until visit answers false.
	virtual void eachFrom(std::string_view text, std::size_t from, const std::function<bool(found)>& visit) const = 0;
	std::vector<found> allIn(std::string_view text) const;
	std::optional<found> firstIn(std::string_view text) const;

	// Makes ready for one file: fills in its placeholders (nameExpander), and puts what lies outside ASCII in the
	// file's charset, as an edit keeps it.
	void useFor(const std::string& path, const flagValues& flags);
	// Refuses a replacement with characters the file's charset has no byte for.
	void requireEncodable(const std::string& path) const;
	// '' for UTF-8, and where nothing outside ASCII is looked for or written.
	const std::string& charset() const { return fileCharset; }
	const std::string& replacementText() const { return replacement; }

protected:
	virtual const std::string& givenSearch() const = 0;
	virtual void useSearchFor(const std::string& path) = 0;

private:
	std::string givenReplacement;
	// With the file's placeholders filled in, in UTF-8.
	std::string expanded;
	std::string replacement;
	std::string fileCharset;
};

class literalReplacer : public textReplacer {
public:
	literalReplacer(const std::string& search, const std::string& replacement);

	std::size_t windowLines() const override;
	std::string literalText() const override { return search; }
	bool seeksCarriageReturn() const override { return text::contains(given, "\r"); }
	bool seesTextStart() const override { return false; }
	void eachFrom(std::string_view text, std::size_t from, const std::function<bool(found)>& visit) const override;

protected:
	const std::string& givenSearch() const override { return given; }
	void useSearchFor(const std::string& path) override;

private:
	// With \n alone at the end of its lines, as the text searched has it.
	std::string given;
	std::string search;
};

class regexReplacer : public textReplacer {
public:
	regexReplacer(const std::string& barePattern, const std::string& modifiers,
		const std::string& replacement, std::size_t windowLines);

	std::size_t windowLines() const override { return window; }
	std::string literalText() const override { return ""; }
	bool seeksCarriageReturn() const override;
	bool seesTextStart() const override;
	void eachFrom(std::string_view text, std::size_t from, const std::function<bool(found)>& visit) const override;

protected:
	const std::string& givenSearch() const override { return given; }
	void useSearchFor(const std::string& path) override;

private:
	std::string given;
	std::string modifiers;
	std::string pattern;
	std::size_t window;
	// Whether it looks for the byte order mark, which is else no part of the first line.
	bool seeksMark;

	void usePattern(const std::string& barePattern);
};
