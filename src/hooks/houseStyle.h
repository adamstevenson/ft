#pragma once
#include "json.h"
#include "text.h"

#include <string>
#include <vector>

// The mechanical half of the house style, looked for in the text an edit wrote and never in the rest of the file: much
// code is older than its style, and a linter that opens with a thousand findings is one nobody reads.
class houseStyle {
public:
	struct finding {
		// The gate holds a turn for these. What is easy to misread (a ternary beside a string, a class beside others in
		// capitals, a type of TypeScript, a line of which only a part was written) is only said.
		bool isMustFix = false;
		std::string rule;
		std::string message;
		// The line as it stands, with the one above it when the rule is about both; and the line as it is shown.
		std::string text;
		std::string shown;

		// All of it as one text, for a set of findings.
		std::string key() const;
		Json stored() const;
		static finding from(const Json& stored);
		// "app.php: <message>", the line below it.
		std::string words(const std::string& path) const;
	};

	// Findings in words, a line each: the first ones, and how many more there are.
	static std::string listed(const Strings& findings);

	// What was written is judged where it stands in the file, or by itself when there is no such file.
	static std::vector<finding> in(const std::string& path, const std::string& written);
};
