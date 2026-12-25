#include "fileFormat.h"

#include "regex.h"

namespace {
	const std::string NAME = "{name}";

	std::string delimited(const std::string& pattern) {
		if(pattern.empty()) return "~(?!)~";
		return "~" + pattern + "~";
	}
}

const blockStyle& fileFormat::blocks() const {
	static const paragraphBlocks paragraphs;
	return paragraphs;
}

const syntaxCheck& fileFormat::syntax() const {
	static const uncheckedSyntax unchecked;
	return unchecked;
}

std::string fileFormat::declarationOf(const std::string& name) const {
	return delimited(text::replace(NAME, regex::quoted(name), declaration()));
}

std::string fileFormat::outline() const {
	return delimited(outlined());
}

std::string fileFormat::outlined() const {
	return text::replace(NAME, nameShape(), declaration());
}
