#include "processRows.h"

#include "files.h"
#include "ftReport.h"
#include "processDetail.h"
#include "wallClock.h"
#include "wording.h"

#include <algorithm>
#include <array>
#include <numeric>

namespace {
	// This many processes with one command line or more show as one row.
	constexpr std::size_t FOLDED_REPEATS = 3;
	constexpr std::size_t ALIKE_PIDS_SHOWN = 6;
	// Command names a capped listing counts by name in its summary.
	constexpr std::size_t SUMMARY_NAMES = 8;

	// One process, or the children of one parent running one command line alike (a server's workers), which share the
	// row where the first of them comes, so the row's PARENT is every one's parent.
	using Row = ListedProcesses;

	const std::array<std::string, 8> HEADINGS = {"PID", "PARENT", "STATE", "AGE", "CPU", "MEMORY", "STARTED", "COMMAND"};

	// The columns stand in the order of the headings.
	std::string rowText(const std::array<std::string, 8>& columns) {
		return text::format("%8s %8s  %-5s  %7s  %7s  %6s  %-8s  ",
			columns[0].c_str(), columns[1].c_str(), columns[2].c_str(),
			columns[3].c_str(), columns[4].c_str(), columns[5].c_str(), columns[6].c_str()) + columns[7];
	}

	std::string startedAt(long long time) {
		const bool isToday = wallClock::format("Y-m-d", time) == wallClock::format("Y-m-d", wallClock::now());
		if(isToday) return wallClock::format("H:i:s", time);
		return wallClock::format("Y-m-d H:i", time);
	}

	std::string lineOf(const runningProcess& process, std::size_t clip) {
		return rowText({std::to_string(process.pid), std::to_string(process.parent), process.state,
			duration::age(wallClock::now() - process.started), duration::age(process.cpuSeconds),
			byteSize::label(process.residentBytes), startedAt(process.started),
			utf8Text::middleClipped(process.command, clip)});
	}

	// "  [+28 alike: pids 134 135 136 ... 161]" after the first of several processes with one command line, '' for a
	// process alone in its row.
	std::string alikeWords(const Row& alike) {
		const std::size_t others = alike.size() - 1;
		if(others == 0) return "";
		Strings named;
		const std::size_t shown = std::min(others, ALIKE_PIDS_SHOWN);
		for(std::size_t index = 1; index <= shown; index++) named.push_back(std::to_string(alike[index].process.pid));
		std::string pids = text::join(" ", named);
		if(others > ALIKE_PIDS_SHOWN) pids += " ... " + std::to_string(alike.back().process.pid);
		return "  [+" + std::to_string(others) + " alike: pids " + pids + "]";
	}

	std::vector<Row> eachAlone(const ListedProcesses& processes) {
		std::vector<Row> rows;
		for(const listedProcess& listed : processes) rows.push_back({listed});
		return rows;
	}

	std::vector<Row> folded(const ListedProcesses& processes) {
		const auto familyOf = [](const listedProcess& listed) { return std::to_string(listed.process.parent)
			+ " " + listed.process.command; };
		std::unordered_map<std::string, std::size_t> sizes;
		for(const listedProcess& listed : processes) sizes[familyOf(listed)]++;
		std::unordered_map<std::string, std::size_t> places;
		std::vector<Row> rows;
		for(const listedProcess& listed : processes) {
			const std::string family = familyOf(listed);
			const auto place = places.find(family);
			if(place != places.end()) {
				rows[place->second].push_back(listed);
				continue;
			}
			if(sizes[family] >= FOLDED_REPEATS) places[family] = rows.size();
			rows.push_back({listed});
		}
		return rows;
	}

	// Which rows a capped table shows: the rows that stand for the most processes are kept first, since leaving one
	// out hides them all, then the oldest of the rest.
	std::vector<bool> withinLimit(const std::vector<Row>& rows, std::size_t limit) {
		std::vector<std::size_t> places(rows.size());
		std::iota(places.begin(), places.end(), std::size_t{0});
		std::stable_sort(places.begin(), places.end(), [&](std::size_t left, std::size_t right) {
			return rows[left].size() > rows[right].size();
		});
		if(places.size() > limit) places.resize(limit);
		std::vector<bool> isShown(rows.size(), false);
		for(const std::size_t place : places) isShown[place] = true;
		return isShown;
	}

	// "php 70, sleep 30, bash 12, 3 other names", so a capped listing still says what is running.
	std::string byCommandName(const ListedProcesses& processes) {
		orderedMap<std::string, long long> counts;
		for(const listedProcess& listed : processes) {
			const std::string& command = listed.process.command;
			counts[files::nameOf(command.substr(0, command.find(' ')))]++;
		}
		counts.sort([](const auto& left, const auto& right) { return left.second > right.second; });
		Strings parts;
		for(const auto& [name, count] : counts) {
			if(parts.size() == SUMMARY_NAMES) break;
			parts.push_back(name + " " + std::to_string(count));
		}
		if(counts.size() > SUMMARY_NAMES) {
			parts.push_back(quantity::of(counts.size() - SUMMARY_NAMES, "other name", "other names"));
		}
		return text::join(", ", parts);
	}

	void noteLeftOut(const ListedProcesses& processes, const ListedProcesses& leftOut, bool hasPattern) {
		if(leftOut.empty()) return;
		std::string narrow = "limit=N shows more";
		if(!hasPattern) narrow = "pattern=\"...\" lists only the ones you want, or limit=N shows more";
		ftReport::note(std::to_string(leftOut.size()) + " more not shown (" + byCommandName(leftOut) + "); " + narrow);
		ftReport::note("all " + std::to_string(processes.size()) + " by command: " + byCommandName(processes));
	}

	void sortByStart(ListedProcesses& processes) {
		std::stable_sort(processes.begin(), processes.end(), [](const listedProcess& left, const listedProcess& right) {
			return left.process.started < right.process.started;
		});
	}

	// The detail is nullptr for a table without it.
	void printTable(const ListedProcesses& processes, const std::vector<Row>& rows, const processView& view,
		processDetail* detail) {
		const bool isLabelled = !processRows::matchedWhereWords(processes).empty();
		ftReport::label(rowText(HEADINGS) + "\n");
		const std::vector<bool> isShown = withinLimit(rows, view.limit);
		ListedProcesses leftOut;
		const wallClock::keptZone untilPrinted;
		for(std::size_t place = 0; place < rows.size(); place++) {
			const Row& alike = rows[place];
			if(!isShown[place]) {
				leftOut.insert(leftOut.end(), alike.begin(), alike.end());
				continue;
			}
			std::string line = lineOf(alike[0].process, view.clip) + alikeWords(alike);
			if(isLabelled) line += "  [matched " + alike[0].matched + "]";
			ftReport::row(line + "\n", processRows::record(alike[0].process));
			for(std::size_t index = 1; index < alike.size(); index++) {
				ftReport::row("", processRows::record(alike[index].process));
			}
			if(detail != nullptr) detail->print(alike[0].process);
		}
		noteLeftOut(processes, leftOut, view.pattern.isGiven());
	}
}

std::string processRows::matchedWhereWords(const ListedProcesses& processes) {
	long long byArguments = 0;
	long long byPid = 0;
	long long byFolder = 0;
	for(const listedProcess& listed : processes) {
		if(listed.matched == "argv") byArguments++;
		if(listed.matched == "pid") byPid++;
		if(text::startsWith(listed.matched, commandPattern::FOLDER)) byFolder++;
	}
	if(byPid == 0 && byFolder == 0) return "";
	Strings parts = {std::to_string(byArguments) + " by argv"};
	if(byPid > 0) parts.push_back(std::to_string(byPid) + " by pid");
	if(byFolder > 0) parts.push_back(std::to_string(byFolder) + " by working directory");
	return " (" + text::join(", ", parts) + ")";
}

void processRows::print(ListedProcesses processes, const processView& view) {
	sortByStart(processes);
	if(!view.isDetailed) return printTable(processes, folded(processes), view, nullptr);
	processDetail detail;
	printTable(processes, eachAlone(processes), view, &detail);
}

std::string processRows::record(const runningProcess& process) {
	if(!ftReport::keepsData()) return "";
	return text::join("\t", {std::to_string(process.pid), std::to_string(process.parent), process.state,
		std::to_string(wallClock::now() - process.started), std::to_string(process.cpuSeconds),
		std::to_string(process.residentBytes), wallClock::format("Y-m-d\\TH:i:s\\Z", process.started, "UTC"),
		process.command}) + "\n";
}
