#include "numberStatistics.h"

#include "fail.h"
#include "regex.h"

#include <algorithm>
#include <cmath>

namespace {
	const Strings NAMED = {"count", "sum", "mean", "min", "max", "median", "stddev"};
	const std::string PERCENTILE = "~^p([1-9]\\d?)$~";
	const std::string SEPARATOR = "~[\\s,]+~";

	// The population standard deviation: these are all the numbers, not a sample of them.
	double deviationOf(const std::vector<double>& numbers, double mean) {
		double squares = 0;
		for(const double number : numbers) squares += (number - mean) * (number - mean);
		return std::sqrt(squares / static_cast<double>(numbers.size()));
	}
}

numberStatistics::numberStatistics(std::vector<double> given, const numberTotals& totals, percentiles method)
	: numbers(std::move(given)), totals(totals), method(method) {}

Strings numberStatistics::wantedIn(const std::string& list) {
	Strings wanted;
	for(const std::string& name : regex::split(SEPARATOR, list)) {
		if(name.empty()) continue;
		wanted.push_back(name);
		if(text::isOneOf(name, NAMED) || isPercentile(name)) continue;
		fail("unknown statistic " + name + "; use " + text::join(", ", NAMED) + ", or pN for a percentile such as p90");
	}
	return wanted;
}

bool numberStatistics::isPercentile(const std::string& name) {
	return regex::matches(PERCENTILE, name);
}

double numberStatistics::statistic(const std::string& name) {
	if(name == "count") return static_cast<double>(numbers.size());
	if(name == "mean") return totals.mean();
	if(name == "stddev") return deviationOf(numbers, totals.mean());
	if(const std::optional<numberTotals::total> total = totals.named(name)) return total->value();
	if(name == "median") return percentile(50);
	const std::size_t percent = static_cast<std::size_t>(text::toInteger(name.substr(1)));
	if(method == percentiles::LINEAR) return percentile(percent);
	// The value at rank ceil(N% of the count), 1-based: always one of the numbers.
	return atRank((percent * numbers.size() + 99) / 100 - 1);
}

// Linear interpolation between the two nearest ranks, so the median of an even count is the mean of its middle pair.
// The rank is worked out in hundredths, as whole numbers: 7% of 100 is 7.000000000000001 in doubles.
double numberStatistics::percentile(std::size_t percent) {
	const std::size_t hundredths = percent * (numbers.size() - 1);
	const std::size_t below = hundredths / 100;
	const std::size_t beyond = hundredths % 100;
	const double low = atRank(below);
	if(beyond == 0) return low;
	return low + static_cast<double>(beyond) / 100 * (atRank(below + 1) - low);
}

double numberStatistics::atRank(std::size_t rank) {
	const auto [place, isNew] = settled.insert(rank);
	if(!isNew) return numbers[rank];
	auto from = numbers.begin();
	auto to = numbers.end();
	if(place != settled.begin()) from += static_cast<std::ptrdiff_t>(*std::prev(place) + 1);
	if(std::next(place) != settled.end()) to = numbers.begin() + static_cast<std::ptrdiff_t>(*std::next(place));
	std::nth_element(from, numbers.begin() + static_cast<std::ptrdiff_t>(rank), to);
	return numbers[rank];
}
