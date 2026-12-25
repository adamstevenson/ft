#include "tableColumnCall.h"

#include "compression.h"
#include "files.h"
#include "json.h"
#include "regex.h"
#include "shownPath.h"
#include "tableRows.h"

#include <algorithm>

namespace {
	const std::string TABLE_NAME = std::string("~\\.(csv|tsv)") + compression::SUFFIX_PATTERN + "?$~i";
	const std::string COLUMN = "<column>";
	const std::string CONDITION = "<column>=<value>";

	Json callOver(const std::string& path, const Strings& where) {
		Json call = Json::object({{"file", shownPath::whole(path)}});
		if(!where.empty()) call["where"] = where;
		return call;
	}

	Strings whereOf(const flagValues& flags) {
		if(!flags.has("--where")) return {};
		return {flags.text("--where")};
	}

	// ft_table totals a column with sum; any other statistic is in its column summary (min, max, mean, sum).
	std::string statsCall(const std::string& path, const std::string& column, const Strings& where,
		const Strings& wanted) {
		Json call = callOver(path, where);
		std::string parameter = "columns";
		if(wanted == Strings{"sum"}) parameter = "sum";
		call[parameter] = column;
		return call.plain();
	}

	std::string tallyCall(const std::string& path, const std::string& column, const Strings& where) {
		Json call = callOver(path, where);
		call["by"] = column;
		return call.plain();
	}
}

std::string tableColumnCall::forField(const Strings& paths, const std::string& field,
	const flagValues& flags, const Strings& wanted) {
	for(const std::string& path : paths) {
		if(isTable(path, field)) return statsCall(path, field, whereOf(flags), wanted);
	}
	return "";
}

std::string tableColumnCall::forPattern(const std::string& path, const Strings& wanted) {
	return statsCall(path, COLUMN, {CONDITION}, wanted);
}

std::string tableColumnCall::forTally(const std::string& path) {
	return tallyCall(path, COLUMN, {});
}

std::string tableColumnCall::forColumnTally(const std::string& path, const std::string& field,
	const flagValues& flags) {
	return tallyCall(path, field, whereOf(flags));
}

bool tableColumnCall::isTableName(const std::string& path) {
	return regex::matches(TABLE_NAME, path);
}

bool tableColumnCall::isTable(const std::string& path, const std::string& field) {
	return files::isFile(path) && (isTableName(path) || hasColumn(path, field));
}

bool tableColumnCall::hasColumn(const std::string& path, const std::string& field) {
	const std::string wanted = text::lower(field);
	const auto isWanted = [&](const std::string& name) { return text::lower(name) == wanted; };
	// All the keys of JSON Lines are known only once the whole file is read, and most stand in its first lines.
	const Strings firstKeys = tableRows::firstKeys(path);
	if(std::any_of(firstKeys.begin(), firstKeys.end(), isWanted)) return true;
	const Strings header = tableRows::possibleHeader(path);
	return std::any_of(header.begin(), header.end(), isWanted);
}
