#pragma once
#include "numberTotals.h"
#include "text.h"

#include <set>
#include <string>
#include <vector>

// The statistics ft stats gives of a list of numbers, by name.
class numberStatistics {
public:
	// How a percentile that falls between two numbers is taken.
	enum class percentiles { LINEAR, NEAREST_RANK };

	// The totals are those of the numbers, and outlive it.
	numberStatistics(std::vector<double> numbers, const numberTotals& totals, percentiles method);

	// The names of a comma-separated list; an unknown one is refused.
	static Strings wantedIn(const std::string& list);
	static bool isPercentile(const std::string& name);

	double statistic(const std::string& name);

private:
	// In ascending order only at the ranks settled so far: those before a settled one are no larger, those after it no
	// smaller. A few percentiles of millions of numbers need no more than that.
	std::vector<double> numbers;
	std::set<std::size_t> settled;
	const numberTotals& totals;
	percentiles method;

	double percentile(std::size_t percent);
	// The number at this place, counted from 0, were they all in ascending order.
	double atRank(std::size_t rank);
};
