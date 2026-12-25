#pragma once
#include "clippedText.h"
#include "text.h"

#include <string>

// How much of an answer is shown.
struct httpDisplay {
	// Bytes of body, and of one that is JSON.
	std::size_t maxBody = 0;
	std::size_t maxJson = 0;
	// HTML as markup.
	bool raw = false;
	bool allHeaders = false;
};

// A response body as a reader wants it: JSON laid out, HTML as its title and text, other text as it came, binary
// not at all, each clipped to a byte limit that says what it left out.
class httpBodyView {
public:
	static void write(const std::string& body, const std::string& mediaType, const httpDisplay& display);
	// The body as lines of readable text, for setting two bodies side by side: JSON pretty-printed, HTML as its
	// title and one line per block of page text, other text as it came.
	static Strings textLines(const std::string& body, const std::string& mediaType);
	static bool isText(const std::string& body);
	static bool isJson(const std::string& mediaType);

private:
	static bool isHtml(const std::string& mediaType);
	static void writeJson(const std::string& body, const httpDisplay& display);
	static void writeHtml(const std::string& body, std::size_t limit);
	static std::string title(const std::string& html);
	static Strings htmlLines(const std::string& html);
	static std::string plainText(const std::string& markup);
	static void writeClipped(const std::string& heading, const std::string& text, std::size_t limit);
	static void writeUnder(const std::string& heading, const clippedText& shown);
};
