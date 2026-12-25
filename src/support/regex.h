#pragma once
#include "text.h"

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// PCRE over byte strings. A pattern is written with its delimiters and modifiers, '~^\d+$~i', so one
// can be read off a caller's line and joined from parts. The modifiers are i m s x u A D U, and C, which reads the
// text as UTF-8 characters without changing what \w and \d mean, as u does, and with either takes a byte that belongs to
// no character for one of its own, where u alone gives up.
namespace regex {
	struct group {
		std::string text;
		// Where the group starts in the subject; -1 when it took no part in the match.
		long long offset = -1;
	};

	class match {
	public:
		std::vector<group> groups;
		// The pattern's group names, nothing when it has none.
		std::shared_ptr<const std::map<std::string, std::size_t>> names;

		// A group's text, '' for one that took no part or does not exist.
		const std::string& operator[](std::size_t number) const;
		const std::string& named(const std::string& name) const;
		bool has(std::size_t number) const;
		long long offset() const { return groups[0].offset; }
		std::size_t length() const { return groups[0].text.size(); }
		std::size_t end() const { return static_cast<std::size_t>(offset()) + length(); }
	};

	// What a replace puts in the place of one match.
	struct substitution {
		std::size_t offset;
		std::size_t length;
		std::string replacement;
		// How many bytes the match had before the offset, which a \K in the pattern keeps out of it.
		std::size_t keptBefore = 0;

		std::size_t matchStart() const { return offset - keptBefore; }
		std::size_t end() const { return offset + length; }
	};

	bool matches(const std::string& pattern, std::string_view subject);
	std::optional<match> first(const std::string& pattern, std::string_view subject, std::size_t from = 0);
	// The first match's groups as views into the subject, for a search run on every line of a large file: whether there
	// is one. The view of a group that took no part has no data().
	bool find(const std::string& pattern, std::string_view subject,
		std::vector<std::string_view>& groups, std::size_t from = 0);
	std::vector<match> all(const std::string& pattern, std::string_view subject);
	// Where each match starts and ends, in order, until visit answers false: for a subject with more matches than are
	// to be held.
	void eachSpan(const std::string& pattern, std::string_view subject,
		const std::function<bool(std::size_t start, std::size_t end)>& visit);
	long long count(const std::string& pattern, std::string_view subject);

	// The template takes $1, ${1} and \1. A limit below 0 replaces every match.
	std::string replace(const std::string& pattern, const std::string& with, std::string_view subject,
		long long limit = -1,
		long long* count = nullptr);
	// What replace would do from an offset on, match by match, until visit answers false.
	void eachSubstitution(const std::string& pattern, const std::string& with, std::string_view subject,
		const std::function<bool(substitution)>& visit, std::size_t from = 0);
	std::string replaceEach(const std::string& pattern, const std::function<std::string(const match&)>& with,
		std::string_view subject);

	// The pieces between matches; keepEmpty=false leaves out the empty ones.
	Strings split(const std::string& pattern, std::string_view subject, long long limit = -1, bool keepEmpty = true);
	// The texts the pattern matches, or those it does not.
	Strings kept(const std::string& pattern, const Strings& texts);
	Strings dropped(const std::string& pattern, const Strings& texts);

	// The text with every character special in a pattern escaped, and the delimiter ~ with them.
	std::string quoted(std::string_view text);

	// '' when the pattern compiles, else what is wrong with it and where.
	std::string problem(const std::string& pattern);
	// Whether the last call here gave up (too many steps, a subject that is not UTF-8 under u). It then answered as if
	// nothing matched, and count(), replace(), split() and those that visit each match as if nothing more did. Every
	// call sets it anew, for its own thread.
	bool lastFailed();
	int groupCount(const std::string& pattern);
	// Whether a match may hold no text, as one of x* or \b does.
	bool canMatchEmpty(const std::string& pattern);
}
