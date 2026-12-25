#include "copiedQuotes.h"

namespace {
	bool takesNoQuotes(const Json& definition) {
		if(definition["bare"].truthy()) return true;
		const std::string type = definition["type"].text();
		return type == "integer" || type == "number";
	}

	// "+128k" and '+128k' lose the pair, +128k" and "+128k lose the stray one.
	std::string withoutQuotes(const std::string& value) {
		if(value.find_first_of("\"'") == text::npos) return value;
		const std::string trimmed = text::trim(value);
		const char quote = trimmed.front();
		const bool isWrapped = trimmed.size() > 1 && (quote == '"' || quote == '\'') && trimmed.back() == quote;
		if(isWrapped) return text::trim(std::string_view(trimmed).substr(1, trimmed.size() - 2));
		return text::trim(trimmed, "\"'");
	}
}

copiedQuotes::reading copiedQuotes::unquoted(const Json& params, const Json& values) {
	reading read{values, {}};
	for(const auto& [name, definition] : params.fields()) {
		const Json& given = values[name];
		if(!given.isText() || !takesNoQuotes(definition)) continue;
		const std::string value = withoutQuotes(given.text());
		if(value == given.text()) continue;
		read.notes.push_back(name + " was read as " + value + ", without the quotes around it");
		read.values[name] = value;
	}
	return read;
}
