#pragma once
#include <cstddef>
#include <functional>

// One piece of work done for many items by several threads.
namespace parallelWork {
	// What opening and reading one more file costs beside its bytes.
	constexpr long long FILE_COST_BYTES = 16384;

	// Calls work with every index below count, lowest first, each from one of as many threads as the cost, in bytes
	// read, is worth. No further index is given out once a call answers false. An error a call stops with is raised
	// here once every thread is done.
	void each(std::size_t count, long long costBytes, const std::function<bool(std::size_t index)>& work);
}
