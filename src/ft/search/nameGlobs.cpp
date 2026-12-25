#include "nameGlobs.h"

#include "fail.h"
#include "regex.h"
#include "wording.h"

#include <algorithm>
#include <fnmatch.h>
#include <optional>

namespace {
	constexpr std::string_view SEPARATORS = ",";
	constexpr std::string_view FILE_SEPARATORS = ",|";
	const std::string GLOBSTAR = "**";
	// A brace list as the shell expands it: {a,b} holds a comma; a list nested in another is not read.
	const std::string BRACE_LIST = "~\\{([^{}]*,[^{}]*)\\}~";
	// Every further brace list at least doubles the number of globs.
	constexpr long long MOST_CHOICES = 100000;
	// Every choice repeats the text around its list.
	constexpr long long MOST_BYTES_OF_CHOICES = 268435456;
	// fnmatch() calls itself for each such part of a path, with about 2 KB of stack every time.
	constexpr long long MOST_WILDCARD_PARTS = 100;

	void addEntry(Strings& entries, std::string_view piece) {
		const std::string entry = text::trim(piece);
		if(!entry.empty()) entries.push_back(entry);
	}

	// A separator parts two entries only outside a brace list, since *.{jpg,png} is one entry. It is inside one when the
	// next brace after it closes.
	Strings split(std::string_view spec, std::string_view separators) {
		Strings entries;
		std::size_t start = 0;
		std::size_t brace = spec.find_first_of("{}");
		std::size_t at = spec.find_first_of(separators);
		while(at != text::npos) {
			if(brace < at) brace = spec.find_first_of("{}", at);
			if(brace == text::npos || spec[brace] == '{') {
				addEntry(entries, spec.substr(start, at - start));
				start = at + 1;
			}
			at = spec.find_first_of(separators, at + 1);
		}
		addEntry(entries, spec.substr(start));
		return entries;
	}

	// Counted along the first choice of each list, as the lists after it are the same for every choice.
	void refuseManyChoices(const std::string& glob) {
		long long choices = 1;
		std::string first = glob;
		while(const std::optional<regex::match> list = regex::first(BRACE_LIST, first)) {
			const std::string listed = (*list)[1];
			choices *= text::countOf(listed, ",") + 1;
			if(choices > MOST_CHOICES) {
				fail("the brace lists of a glob name over " + quantity::readable(MOST_CHOICES, "glob", "globs")
					+ ", each list times the others; use fewer lists");
			}
			const std::size_t start = static_cast<std::size_t>(list->offset());
			first.replace(start, list->end() - start, listed.substr(0, listed.find(',')));
		}
		if(choices * static_cast<long long>(first.size()) <= MOST_BYTES_OF_CHOICES) return;
		fail("the brace lists of a glob name over 256MB of globs, as each choice repeats the text around its list; "
			"use fewer lists or a shorter glob");
	}

	void refuseManyWildcards(const std::string& glob) {
		const Strings parts = text::split("/", glob);
		const long long count = std::count_if(parts.begin(), parts.end(),
			[](const std::string& part) { return part.find_first_of("*?[") != text::npos; });
		if(count <= MOST_WILDCARD_PARTS) return;
		fail("a glob may have " + std::to_string(MOST_WILDCARD_PARTS) + " folder and file names with a wildcard, and this one "
			"has " + std::to_string(count) + "; one ** stands for any number of folders");
	}

	Strings choicesOf(const std::string& glob) {
		const std::optional<regex::match> list = regex::first(BRACE_LIST, glob);
		if(!list) return {glob};
		const std::string before = glob.substr(0, static_cast<std::size_t>(list->offset()));
		const std::string after = glob.substr(list->end());
		Strings globs;
		for(const std::string& choice : text::split(",", (*list)[1])) {
			const Strings further = choicesOf(before + choice + after);
			globs.insert(globs.end(), further.begin(), further.end());
		}
		return globs;
	}

	// Whether the glob, which names a **, matches the path, both by their names between the slashes. A name that does not
	// match is given to the last ** alone, which goes on by one folder, so no part of a path is tried over and over.
	bool matchesAnyDepth(const Strings& glob, const Strings& path) {
		const std::size_t globSize = glob.size();
		const std::size_t pathSize = path.size();
		std::size_t globAt = 0;
		std::size_t pathAt = 0;
		std::optional<std::size_t> afterStars;
		std::size_t passedByStars = 0;
		while(pathAt < pathSize) {
			if(globAt < globSize && glob[globAt] == GLOBSTAR) {
				globAt++;
				// The last ** takes all that is below a folder, and not the folder.
				if(globAt == globSize) return true;
				afterStars = globAt;
				passedByStars = pathAt;
			} else if(globAt < globSize && fnmatch(glob[globAt].c_str(), path[pathAt].c_str(), 0) == 0) {
				globAt++;
				pathAt++;
			} else {
				if(!afterStars) return false;
				globAt = *afterStars;
				passedByStars++;
				pathAt = passedByStars;
			}
		}
		return globAt == globSize;
	}
}

Strings nameGlobs::parse(const std::string& spec) {
	Strings globs;
	for(const std::string& entry : entries(spec)) {
		const Strings choices = expanded(entry);
		globs.insert(globs.end(), choices.begin(), choices.end());
	}
	return globs;
}

Strings nameGlobs::entries(const std::string& spec) {
	return split(spec, SEPARATORS);
}

Strings nameGlobs::fileEntries(const std::string& spec) {
	return split(spec, FILE_SEPARATORS);
}

Strings nameGlobs::expanded(const std::string& glob) {
	refuseManyChoices(glob);
	return choicesOf(glob);
}

Strings nameGlobs::expandedForPaths(const std::string& glob) {
	Strings globs = expanded(glob);
	for(const std::string& each : globs) refuseManyWildcards(each);
	return globs;
}

bool nameGlobs::hasBraceList(const std::string& glob) {
	return regex::matches(BRACE_LIST, glob);
}

bool nameGlobs::anyMatch(const std::string& name, const Strings& globs, int flags) {
	return std::any_of(globs.begin(), globs.end(), [&](const std::string& glob) {
		return fnmatch(glob.c_str(), name.c_str(), flags) == 0;
	});
}

bool nameGlobs::anyPathMatch(const std::string& path, const Strings& globs) {
	return std::any_of(globs.begin(), globs.end(), [&](const std::string& glob) {
		if(!text::contains(glob, GLOBSTAR)) return fnmatch(glob.c_str(), path.c_str(), FNM_PATHNAME) == 0;
		return matchesAnyDepth(text::split("/", glob), text::split("/", path));
	});
}
