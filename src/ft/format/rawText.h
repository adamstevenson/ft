#pragma once
#include <string>
#include <string_view>

// A text in which every character stands for itself, up to an end that its opening names: a backslash, a quote or a
// brace in it is no more than that. Each language that has them writes the opening in its own way.
namespace rawText {
	struct opening {
		// The bytes from its first character to where the text begins; 0 when none opens there.
		std::size_t length = 0;
		std::string end = "";
	};

	// Tells whether one opens at a place of a line.
	using finder = opening (*)(std::string_view line, std::size_t at);

	// <!--...--> of HTML and XML, a comment that is read alike.
	opening ofMarkup(std::string_view line, std::size_t at);
	// R"mark(...)mark" of C++, asked at the R.
	opening ofCpp(std::string_view line, std::size_t at);
	// r"..." and r#"..."# of Rust, asked at the r.
	opening ofRust(std::string_view line, std::size_t at);
	// #"..."# of Swift, asked at the first #.
	opening ofSwift(std::string_view line, std::size_t at);
	// $$...$$ and $mark$...$mark$ of PostgreSQL, asked at the first $.
	opening ofSql(std::string_view line, std::size_t at);
	// [[...]] and [=[...]=] of Lua, asked at the first [, and its comments, asked at the first -: --[[...]] runs over
	// lines, and any other ends with its line.
	opening ofLua(std::string_view line, std::size_t at);
}
