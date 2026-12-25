#include "argParser.h"
#include "columnSummary.h"
#include "commands.h"
#include "decodedFile.h"
#include "encoding.h"
#include "fail.h"
#include "fileProbe.h"
#include "files.h"
#include "ftReport.h"
#include "json.h"
#include "orderedMap.h"
#include "process.h"
#include "regex.h"
#include "shownPath.h"
#include "tableProducts.h"
#include "tableQuery.h"
#include "toolMentions.h"
#include "wording.h"

#include <algorithm>
#include <unordered_set>

namespace {
	const std::string USAGE = "usage: ft table [--delimiter <d>] [--columns <list>] [--where] "
		"[--sum <list>] [--by <list> [--mean <list>]]"
		" [--limit <n>] <file> (--where reads conditions from stdin, one or more per line)";
	constexpr long long DEFAULT_ROWS = 5;
	constexpr long long DEFAULT_MATCHED_ROWS = 20;
	constexpr long long DEFAULT_GROUPS = 50;
	constexpr std::size_t CELL_WIDTH = 30;
	// A column name that needs no quotes in a call.
	const std::string PLAIN_NAME = "~^[^\\s\"'\\\\]+$~D";

	// --where reads its conditions from stdin, one line per item of the list the MCP face hands over.
	Strings conditionLines(const flagValues& flags) {
		Strings lines;
		if(!flags.has("--where")) return lines;
		for(const std::string& line : text::split("\n", console::input())) {
			const std::string condition = text::trim(line);
			if(!condition.empty()) lines.push_back(condition);
		}
		return lines;
	}

	// A number that is cut is another number.
	std::string cellShown(const std::string& cell) {
		if(writtenNumber::of(cell).isNumber()) return cell;
		return utf8Text::clipped(cellInRow(cell), CELL_WIDTH);
	}

	std::string aligned(const Strings& cells, const std::vector<std::size_t>& widths) {
		std::string line;
		for(std::size_t column = 0; column < cells.size(); column++) {
			const std::string shown = cellShown(cells[column]);
			line += shown + std::string(widths[column] - encoding::length(shown) + 2, ' ');
		}
		return text::trimRight(line);
	}

	// Shown: the header and rows aligned, each cell clipped. Data: each row's cells, tab-separated.
	void emitRows(const Strings& names, const std::vector<Strings>& rows) {
		if(rows.empty()) return;
		std::vector<std::size_t> widths(names.size());
		const auto widen = [&](const Strings& cells) {
			for(std::size_t column = 0; column < cells.size(); column++) {
				widths[column] = std::max(widths[column], encoding::length(cellShown(cells[column])));
			}
		};
		widen(names);
		for(const Strings& cells : rows) widen(cells);
		ftReport::label(aligned(names, widths) + "\n");
		for(const Strings& cells : rows) {
			ftReport::row(aligned(cells, widths) + "\n", text::join("\t", cellsInRow(cells)) + "\n");
		}
	}

	void noteRagged(const tableQuery::counts& counted, std::size_t width) {
		if(counted.ragged == 0) return;
		ftReport::note(quantity::of(counted.ragged, "row has", "rows have")
			+ " a field count other than the header's " + std::to_string(width)
			+ " (first: row " + std::to_string(counted.firstRagged) + ")");
	}

	// What the counts leave out, and what there is to say of the cells the conditions looked at.
	void noteLeftOut(const tableQuery::counts& counted) {
		for(const std::string& note : counted.notes) ftReport::note(note);
		for(const std::string& note : counted.aboutCells) ftReport::note(note);
	}

	// How the cells of a column were read, in one group or in all of them together.
	struct cellsRead {
		writtenForms forms;
		long long texts = 0;
		// Whether the totals do.
		bool keepEveryDigit = true;
		// How far off a sum of them may be.
		double sumError = 0;

		void add(const columnTotals& totals) {
			forms.join(totals.forms());
			texts += totals.textCount();
			keepEveryDigit = keepEveryDigit && totals.keepEveryDigit();
			sumError = std::max(sumError, totals.sumError());
		}
	};

	void noteLostDigits(const std::string& column, const cellsRead& read) {
		if(read.keepEveryDigit) return;
		const std::string rounded = read.forms.roundedWords("cell", "cells");
		if(!rounded.empty()) ftReport::note(column + ": " + rounded);
		if(read.sumError > 0) ftReport::note(column + ": " + numberTotals::sumErrorWords(read.sumError));
	}

	// What the totals of a column may have missed or read otherwise than it is written.
	void noteCells(const std::string& column, const cellsRead& read, long long cells, const std::string& totals) {
		const std::string written = read.forms.words("cell", "cells");
		if(!written.empty()) ftReport::note(column + ": " + written);
		noteLostDigits(column, read);
		if(read.texts == 0) return;
		ftReport::note(column + ": " + std::to_string(read.texts) + " of " + std::to_string(cells)
			+ " cells are not numbers, so the " + totals + " out");
	}

	// The table a call reads, opened, with what it asks of the rows.
	struct openTable {
		std::string path;
		tableRows& rows;
		const tableQuery& query;
		tableProducts products;

		// "orders.csv: 1200 rows, 8 columns, comma-separated"
		std::string described(long long rowCount) const {
			std::string separated = rows.format();
			const std::string howRead = decodedFile::howRead(path);
			if(!howRead.empty()) separated += ", " + howRead;
			return shownPath::of(path) + ": " + quantity::of(rowCount, "row", "rows") + ", "
				+ quantity::of(rows.header().size(), "column", "columns") + ", " + separated;
		}

		std::string wanted() const {
			return text::join(" and ", query.conditions());
		}

		bool matchesNothing(const tableQuery::counts& counted) const {
			return query.filters() && counted.matched == 0;
		}

		int noResult(const tableQuery::counts& counted) const {
			std::string sentence = described(counted.rows) + "; no row matches " + wanted();
			for(const std::string& words : counted.aboutCells) sentence += "; " + words;
			return ftReport::noResult(sentence);
		}
	};

	void addCell(columnSummary& summary, const tableRow& row, std::size_t column, const tableProducts&) {
		summary.add(cellAt(row, column));
	}

	void addCell(columnTotals& totals, const tableRow& row, std::size_t column, const tableProducts& products) {
		if(products.isRounded(column)) {
			totals.addRounded(cellAt(row, column));
		} else {
			totals.add(cellAt(row, column));
		}
	}

	struct rowGroup {
		long long rows = 0;
		// Of the columns grouped by.
		Strings values;
		// Of the summed columns, then of the averaged ones.
		std::vector<columnTotals> totals;
	};

	using rowGroups = orderedMap<std::string, rowGroup>;

	// The columns an answer by group is made of.
	struct groupColumns {
		Columns grouped;
		Columns summed;
		Columns meaned;

		// Those with totals, in the order a rowGroup has them.
		Columns totalled() const {
			Columns both = summed;
			both.insert(both.end(), meaned.begin(), meaned.end());
			return both;
		}
	};

	// What each column read held in all the groups together, a column both summed and averaged once.
	void noteGroupedCells(const rowGroups& groups, const Strings& header, const Columns& totalled, long long rowCount) {
		for(auto column = totalled.begin(); column != totalled.end(); ++column) {
			if(std::find(totalled.begin(), column, *column) != column) continue;
			const std::size_t index = static_cast<std::size_t>(column - totalled.begin());
			cellsRead read;
			for(const auto& [value, group] : groups) read.add(group.totals[index]);
			noteCells(cellInRow(header[*column]), read, rowCount, "totals leave them");
		}
	}

	// The columns by names, none for '': one whole name, which may hold a comma, else a list of them.
	Columns groupedColumns(const std::string& by, const Strings& header) {
		if(by.empty()) return {};
		if(text::isOneOf(by, header)) return {tableQuery::column(by, header)};
		return tableQuery::columnsNamed(by, header);
	}

	// The names as they are printed.
	Strings namesOf(const Columns& columns, const Strings& header) {
		Strings names;
		for(const std::size_t column : columns) names.push_back(cellInRow(header[column]));
		return names;
	}

	// A name as the value of field= in a call to copy: as it stands, or as JSON text where that would not read back.
	std::string fieldValue(const std::string& name) {
		if(regex::matches(PLAIN_NAME, name)) return name;
		return Json(name).plain();
	}

	// The unit separator parts the cells, so a,b with c and a with b,c stay two groups.
	std::string groupKey(const tableRow& row, const Columns& grouped) {
		std::string key = text::trim(cellAt(row, grouped[0]));
		const std::size_t size = grouped.size();
		for(std::size_t index = 1; index < size; index++) key += "\x1f" + text::trim(cellAt(row, grouped[index]));
		return key;
	}

	bool comesBefore(const Strings& left, const Strings& right) {
		const std::size_t size = left.size();
		for(std::size_t index = 0; index < size; index++) {
			const auto order = text::compareNaturally(left[index], right[index]);
			if(order != 0) return order < 0;
		}
		return false;
	}

	// Measured: ids written in two letter cases were counted as two each.
	void noteCases(const rowGroups& groups, const Columns& grouped, const Strings& header) {
		std::unordered_set<std::string> folded;
		for(const auto& [value, group] : groups) folded.insert(text::lower(value));
		if(folded.size() == groups.size()) return;
		std::string words = quantity::of(folded.size(), "group", "groups")
			+ " when letter case is ignored";
		if(grouped.size() == 1) {
			words += toolMentions::advice(": ft_tally field=" + fieldValue(header[grouped[0]])
				+ " ignore_case=true counts them as one");
		}
		ftReport::note(words);
	}

	// A pass that sums up each group, into groups in order of their values.
	tableQuery::counts summedByGroup(openTable& table, const groupColumns& columns, rowGroups& groups) {
		const Columns totalled = columns.totalled();
		const std::size_t totalCount = totalled.size();
		const tableQuery::counts counted = table.query.eachMatch(table.rows, [&](tableRow& row) {
			table.products.extend(row);
			rowGroup& entered = groups[groupKey(row, columns.grouped)];
			if(entered.rows == 0) {
				for(const std::size_t column : columns.grouped) {
					entered.values.push_back(text::trim(cellAt(row, column)));
				}
				entered.totals.resize(totalCount);
			}
			entered.rows++;
			for(std::size_t index = 0; index < totalCount; index++) {
				addCell(entered.totals[index], row, totalled[index], table.products);
			}
		});
		groups.sort([](const auto& left, const auto& right) { return comesBefore(left.second.values, right.second.values); });
		return counted;
	}

	Strings groupTitles(const groupColumns& columns, const Strings& header) {
		Strings titles = namesOf(columns.grouped, header);
		titles.push_back("rows");
		for(const std::string& name : namesOf(columns.summed, header)) titles.push_back("sum " + name);
		for(const std::string& name : namesOf(columns.meaned, header)) titles.push_back("mean " + name);
		return titles;
	}

	// The cells under groupTitles().
	Strings groupCells(const rowGroup& group, std::size_t summedCount) {
		Strings cells = group.values;
		cells.push_back(std::to_string(group.rows));
		const std::size_t totalCount = group.totals.size();
		for(std::size_t index = 0; index < totalCount; index++) {
			if(index < summedCount) {
				cells.push_back(group.totals[index].sumText());
			} else {
				cells.push_back(group.totals[index].meanText());
			}
		}
		return cells;
	}

	// "4 groups by region, status over 20 rows", then a row for each of the first groups in order of their values: the
	// values, its row count, each sum and each mean. Data: the same cells, tab-separated.
	int reportGroups(openTable& table, const groupColumns& columns, std::size_t limit) {
		rowGroups groups;
		const tableQuery::counts counted = summedByGroup(table, columns, groups);
		if(table.matchesNothing(counted)) return table.noResult(counted);
		const Strings& header = table.products.header();
		ftReport::verdict(quantity::of(groups.size(), "group", "groups")
			+ " by " + text::join(", ", namesOf(columns.grouped, header)) + " over "
			+ quantity::of(counted.matched, "row", "rows") + table.query.words());
		std::vector<Strings> rows;
		for(const auto& [key, group] : groups) {
			if(rows.size() == limit) break;
			rows.push_back(groupCells(group, columns.summed.size()));
		}
		emitRows(groupTitles(columns, header), rows);
		if(groups.size() > limit) {
			ftReport::note(quantity::of(groups.size() - limit, "more group", "more groups")
				+ "; limit=N shows more");
		}
		noteRagged(counted, table.rows.header().size());
		noteGroupedCells(groups, header, columns.totalled(), counted.matched);
		noteCases(groups, columns.grouped, header);
		noteLeftOut(counted);
		return FT_OK;
	}

	// A pass that sums up these columns, each in a summary or only its totals, and hands each row on to take after that.
	template<typename Summary>
	tableQuery::counts summedUp(openTable& table, const Columns& columns, std::vector<Summary>& summaries,
		const std::function<void(const tableRow&)>& take) {
		summaries.resize(columns.size());
		return table.query.eachMatch(table.rows, [&](tableRow& row) {
			table.products.extend(row);
			for(std::size_t index = 0; index < columns.size(); index++) {
				addCell(summaries[index], row, columns[index], table.products);
			}
			take(row);
		});
	}

	// --sum answers with the totals alone: the verdict says them, each row is column TAB sum. The notes say what a sum
	// may have missed: rows the CSV did not split as its header, cells that are not numbers.
	int reportSums(openTable& table, const Columns& summed) {
		std::vector<columnTotals> sums;
		const tableQuery::counts counted = summedUp(table, summed, sums, [](const tableRow&) {});
		if(table.matchesNothing(counted)) return table.noResult(counted);
		const Strings names = namesOf(summed, table.products.header());
		Strings totals;
		std::size_t width = 0;
		for(std::size_t index = 0; index < names.size(); index++) {
			totals.push_back(sums[index].sumText());
			width = std::max(width, encoding::length(names[index]));
		}
		ftReport::verdict("sum of " + text::join(", ", names) + " over " + quantity::of(counted.matched, "row", "rows")
			+ table.query.words() + ": " + text::join(", ", totals));
		for(std::size_t index = 0; index < names.size(); index++) {
			ftReport::row(text::padRight(names[index], width) + "  " + totals[index] + "\n",
				names[index] + "\t" + totals[index] + "\n");
		}
		noteRagged(counted, table.rows.header().size());
		for(std::size_t index = 0; index < names.size(); index++) {
			cellsRead read;
			read.add(sums[index]);
			noteCells(names[index], read, counted.matched, "sum leaves them");
		}
		noteLeftOut(counted);
		return FT_OK;
	}

	void emitSummaries(const Strings& names, const std::vector<columnSummary>& summaries) {
		std::size_t width = 6;
		for(const std::string& name : names) width = std::max(width, encoding::length(name));
		const auto emit = [&](const Strings& cells) {
			ftReport::label(text::trimRight(text::padRight(cells[0], width) + "  " + text::padRight(cells[1], 7) + "  "
				+ text::padLeft(cells[2], 5) + "  " + text::padLeft(cells[3], 8) + "  " + cells[4]) + "\n");
		};
		emit({"column", "type", "empty", "distinct", "values"});
		for(std::size_t index = 0; index < names.size(); index++) {
			const columnSummary& summary = summaries[index];
			emit({names[index], summary.type(), std::to_string(summary.emptyCount()),
				summary.distinctText(), summary.valuesText()});
		}
		for(std::size_t index = 0; index < names.size(); index++) {
			cellsRead read;
			read.add(summaries[index].numbers());
			if(read.texts == 0) noteLostDigits(names[index], read);
		}
	}

	// The profile gives a mean only. Measured: a run wanting a median tried ft_table five times, then wrote a script that
	// miscounted the rows ft_table had counted right; the note names the ft_stats call for the first column of numbers
	// that vary, with the same conditions.
	void noteMedianCall(const openTable& table, const Columns& columns, const std::vector<columnSummary>& summaries) {
		for(std::size_t index = 0; index < columns.size(); index++) {
			const std::string& name = table.rows.header()[columns[index]];
			const std::string type = summaries[index].type();
			const bool holdsNumbers = type == "integer" || type == "number";
			if(!holdsNumbers || name.empty() || summaries[index].distinctText() == "1") continue;
			std::string where;
			if(table.query.filters()) where = " where=" + Json(text::join(" && ", table.query.conditions())).plain();
			ftReport::note(toolMentions::advice("median and percentiles, which this profile does not give: "
				"ft_stats files=" + Json::list({shownPath::whole(table.path)}).plain() + " field=" + fieldValue(name)
				+ where + " stats=median,p95 (method=nearest for nearest-rank)"));
			return;
		}
	}

	// Each column summed up, then the first rows that meet the conditions.
	int reportProfile(openTable& table, Columns columns, long long limit) {
		// A column listed twice is summed up once and printed twice.
		const Columns printedColumns = columns;
		std::unordered_set<std::size_t> seen;
		std::erase_if(columns, [&seen](std::size_t column) { return !seen.insert(column).second; });
		std::vector<columnSummary> summaries;
		std::vector<Strings> printed;
		const tableQuery::counts counted = summedUp(table, columns, summaries, [&](const tableRow& row) {
			if(static_cast<long long>(printed.size()) >= limit) return;
			Strings cells;
			for(const std::size_t column : printedColumns) cells.emplace_back(cellAt(row, column));
			printed.push_back(std::move(cells));
		});
		if(table.matchesNothing(counted)) return table.noResult(counted);
		std::string sentence = table.described(counted.rows);
		if(table.query.filters()) {
			sentence += "; " + std::to_string(counted.matched) + " of " + std::to_string(counted.rows)
				+ " rows match " + table.wanted();
		}
		ftReport::verdict(sentence);
		noteRagged(counted, table.rows.header().size());
		noteLeftOut(counted);
		emitSummaries(namesOf(columns, table.rows.header()), summaries);
		noteMedianCall(table, columns, summaries);
		emitRows(namesOf(printedColumns, table.rows.header()), printed);
		const long long more = counted.matched - static_cast<long long>(printed.size());
		if(limit > 0 && more > 0) {
			ftReport::note(quantity::of(more, "more row", "more rows") + "; raise limit to see more");
		}
		return FT_OK;
	}

	class tableCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};
}

commands::Made commands::table() {
	return std::make_unique<tableCommand>();
}

std::string tableCommand::name() const {
	return "table";
}

std::string tableCommand::summary() const {
	return "a CSV/TSV or JSON Lines file: row count, a summary per column, filtered rows aligned";
}

std::string tableCommand::helpText() const {
	return USAGE + "\n\n"
		"Reads the file with its first row as the header and the delimiter sniffed (or --delimiter). A JSON\n"
		"Lines file (.jsonl, .ndjson, or lines that each hold an object) gives a row per object and a column\n"
		"per key, in the order the keys first appear.\n"
		"Prints the row and column counts, then per column its type, empty count, distinct count and\n"
		"top values or numeric min, max, mean and sum, then --limit rows aligned (default 5, 20 with\n"
		"--where). --where keeps the rows where every condition holds: column=value (or ==), column!=value,\n"
		"column~regex, column!~regex, column>number (also <, >=, <=). A line may join conditions with &&,\n"
		"or with commas, 'and' or spaces (status=refunded,region=EU) when every piece is a condition on a\n"
		"column; a value holding a comma goes on its own line or in quotes. A condition asking for either of\n"
		"two (||, or) is refused. --sum prints only the sum of each listed numeric column\n"
		"over the kept rows; with --by, one row per value of that column, or per combination of the values\n"
		"of several (region,status): its row count, and the --sum and --mean of the listed columns within it,\n"
		"at most --limit rows (default 50).\n"
		" --sum and --mean also take the product of two columns,\n"
		"qty*unit_price, worked out row by row. A row that repeats the header (files joined end to\n"
		"end) is left out of every count, and said to be. A column is named, in any case, or numbered.\n\n"
		+ argParser::optionsHelp(spec());
}

Json tableCommand::spec() const {
	return Json::object({
		{"tool", "table"},
		{"input", "file"},
		{"data", "a cell per selected column, ...; with sum: column, sum; with by: group, rows, each sum, each mean"},
		{"examples", Json::list({Json::object({{"args", Json::list({"{dir}/table.csv"})}, {"expect", "result"}})})},
		{"description", "A CSV or TSV file (awk -F,): rows, per-column type, empties, distinct, "
			"top values or min/max/mean/sum, then rows. where filters (status=active, name~^a, score>50); "
			"sum totals; by=region,status sum=amount groups."},
		{"params", Json::object({
			{"file", Json::object({{"type", "string"}, {"cli", "positional"}, {"path", true}, {"required", true},
				{"terse", true},
				{"description", "The CSV, TSV or JSON Lines file"}})},
			{"where", Json::object({{"type", "array"}, {"cli", "stdin"}, {"flag", "--where"},
				{"description", "Conditions, all must hold"}})},
			{"columns", Json::object({{"type", "string"}, {"cli", "--columns"}, {"placeholder", "list"}, {"commaList", true},
				{"description", "Columns kept: a,b or 2,4"}})},
			{"sum", Json::object({{"type", "string"}, {"cli", "--sum"}, {"placeholder", "list"}, {"commaList", true},
				{"description", "Columns (or a*b) to total"}})},
			{"by", Json::object({{"type", "string"}, {"cli", "--by"}, {"placeholder", "list"}, {"commaList", true},
				{"terse", true}, {"description", "Group by columns"}})},
			{"mean", Json::object({{"type", "string"}, {"cli", "--mean"}, {"placeholder", "list"}, {"commaList", true},
				{"description", "With by: to average"}})},
			{"delimiter", Json::object({{"type", "string"}, {"cli", "--delimiter"}, {"placeholder", "d"},
				{"description", "comma, tab, semicolon, pipe"}})},
			{"limit", Json::object({{"type", "integer"}, {"cli", "--limit"}, {"placeholder", "n"},
				{"description", "Rows shown (5; 20 with where; 50 with by)"}})},
		})},
		{"okExits", Json::list({FT_OK, FT_NO_MATCH})},
		{"records", true},
	});
}

int tableCommand::run(const Strings& arguments) {
	const parsedArguments parsed = argParser::parseSpec(spec(), arguments);
	const flagValues& flags = parsed.flags;
	if(parsed.positional.size() != 1) fail(USAGE);
	const std::string& path = parsed.positional[0];
	// It says why a path is no file. A file may be open but deleted, as a shell's here-document, which it refuses.
	if(!files::isFile(path)) fileProbe::ofDecodedText(path);
	const Strings lines = conditionLines(flags);
	std::optional<char> delimiter;
	if(flags.has("--delimiter")) delimiter = tableRows::delimiterNamed(flags.text("--delimiter"));
	const std::unique_ptr<tableRows> rows = tableRows::ofFile(path, delimiter);
	const Strings& header = rows->header();
	if(header.empty()) return ftReport::noResult(shownPath::of(path) + ": " + rows->missingHeader());
	const tableQuery query(header, lines);
	openTable table{path, *rows, query, tableProducts(header, {flags.text("--sum"), flags.text("--mean")})};
	const Columns summed = tableQuery::columnsNamed(flags.text("--sum"), table.products.header());
	const Columns meaned = tableQuery::columnsNamed(flags.text("--mean"), table.products.header());
	if(!flags.has("--by") && !meaned.empty()) {
		fail("--mean goes with --by; without it the column summary already gives each mean");
	}
	const Columns grouped = groupedColumns(flags.text("--by"), table.products.header());
	Columns columns = tableQuery::columnsNamed(flags.text("--columns"), header);
	if(!columns.empty() && (!grouped.empty() || !summed.empty())) {
		ftReport::note("columns was not used: with by or sum the answer holds only the columns that those and mean"
			" name");
	}
	if(!grouped.empty()) {
		const long long limit = std::max(0LL, flags.integer("--limit", DEFAULT_GROUPS));
		return reportGroups(table, {grouped, summed, meaned}, static_cast<std::size_t>(limit));
	}
	if(!summed.empty()) return reportSums(table, summed);
	if(!flags.has("--columns")) {
		for(std::size_t column = 0; column < header.size(); column++) columns.push_back(column);
	}
	long long limit = DEFAULT_ROWS;
	if(query.filters()) limit = DEFAULT_MATCHED_ROWS;
	limit = std::max(0LL, flags.integer("--limit", limit));
	return reportProfile(table, columns, limit);
}
