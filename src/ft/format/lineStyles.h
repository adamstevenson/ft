#pragma once
#include "blockStyle.h"
#include "codeReader.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

// Blocks of lines indented deeper than the line that opens them.
class indentedBlocks : public blockStyle {
public:
	// How texts are written in a language where one may run on at the left edge and still be part of a block.
	explicit indentedBlocks(std::optional<codeLexis> texts = std::nullopt) : texts(std::move(texts)) {}

	std::vector<lineBlock> openedAtEach(const lineViews& lines, const std::vector<std::size_t>& starts) const override;
	std::vector<lineSpan> all(const lineViews& lines) const override;
	const codeLexis* language() const override;

private:
	std::optional<codeLexis> texts;
};

// Blocks closed by the word end, at the indentation of the line that opens them.
class endedBlocks : public blockStyle {
public:
	// The mark a comment starts with, and how the texts are written that may run on at the left edge.
	endedBlocks(std::string comment, codeLexis texts) : comment(std::move(comment)), texts(std::move(texts)) {}

	std::vector<lineBlock> openedAtEach(const lineViews& lines, const std::vector<std::size_t>& starts) const override;
	std::vector<lineSpan> all(const lineViews& lines) const override;

private:
	std::string comment;
	codeLexis texts;
};

// Sections that run from their header to the next one: [name] in a settings file, FROM in a Dockerfile. A markdown
// heading runs to the next of its level or above. A line that is no header is read by its indentation.
class sectionBlocks : public blockStyle {
public:
	// The header is a pattern with its delimiters. No line of a fenced passage is one, in a text that has them.
	explicit sectionBlocks(std::string header, bool hasFences = false)
		: header(std::move(header)), hasFences(hasFences) {}

	std::vector<lineBlock> openedAtEach(const lineViews& lines, const std::vector<std::size_t>& starts) const override;

private:
	std::string header;
	bool hasFences;

	std::size_t lastOfSection(const lineViews& lines, std::size_t start) const;
};

// SQL statements, which end in a ; or, for a stored program or an if, at the end of its begin.
class statementBlocks : public blockStyle {
public:
	std::vector<lineBlock> openedAtEach(const lineViews& lines, const std::vector<std::size_t>& starts) const override;
	std::vector<lineSpan> all(const lineViews& lines) const override;
	// Knows the comments and the texts of one line alone.
	const codeLexis* language() const override;
};
