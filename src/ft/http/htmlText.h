#pragma once
#include <string>
#include <string_view>

// The text HTML shows.
namespace htmlText {
	// &amp;, &#8217; and &#x2019; as the characters they stand for; what names none stays as it is.
	std::string decoded(std::string_view html);
	// The markup without comments and the elements that hold no page text, a space in place of each.
	std::string visibleMarkup(std::string_view html);
}
