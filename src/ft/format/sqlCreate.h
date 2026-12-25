#pragma once
#include <string>

// What may stand between CREATE and the kind of thing it creates, in any order, as a pattern that ignores case. Kept in
// one place, so that what def finds and what ends as a program do not drift apart.
namespace sqlCreate {
	inline const std::string OPTIONS = "(?:(?:or\\s+(?:replace|alter)|(?:definer|algorithm)\\s*=\\s*\\S+"
		"|sql\\s+security\\s+\\w+|temporary|temp|global|local|unlogged|unique|fulltext|spatial|clustered|nonclustered"
		"|materialized|recursive|aggregate|constraint|editionable|noneditionable)\\s+)*";
}
