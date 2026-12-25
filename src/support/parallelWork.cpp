#include "parallelWork.h"

#include "fail.h"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <sys/resource.h>
#include <thread>
#include <vector>

namespace {
	constexpr std::size_t MOST_THREADS = 16;
	// The work that pays for starting a thread.
	constexpr long long THREAD_WORTH_BYTES = 1048576;

	// What a thread reserves for its stack and its heap, though it uses little of it.
	constexpr rlim_t THREAD_RESERVE_BYTES = 134217728;

	// How many threads fit in the memory the process is held to (ulimit -d and -v).
	std::size_t threadsAllowed() {
		std::size_t allowed = MOST_THREADS;
		for(const auto resource : {RLIMIT_DATA, RLIMIT_AS}) {
			struct rlimit limit = {};
			if(getrlimit(resource, &limit) != 0 || limit.rlim_cur == RLIM_INFINITY) continue;
			allowed = std::min(allowed, static_cast<std::size_t>(limit.rlim_cur / THREAD_RESERVE_BYTES));
		}
		return std::max<std::size_t>(1, allowed);
	}

	std::size_t threadsFor(std::size_t count, long long costBytes) {
		if(count < 2) return 1;
		const std::size_t worth = static_cast<std::size_t>(costBytes / THREAD_WORTH_BYTES) + 1;
		const std::size_t processors = std::max(1U, std::thread::hardware_concurrency());
		return std::min({count, worth, processors, threadsAllowed()});
	}
}

void parallelWork::each(std::size_t count, long long costBytes, const std::function<bool(std::size_t)>& work) {
	std::atomic<std::size_t> next = 0;
	std::mutex problemGuard;
	std::optional<ftError> firstProblem;
	const auto takeShare = [&]() {
		const std::optional<ftError> problem = failureOf([&]() {
			for(std::size_t index = next++; index < count; index = next++) {
				if(!work(index)) next = count;
			}
		});
		if(!problem) return;
		next = count;
		const std::lock_guard<std::mutex> lock(problemGuard);
		if(!firstProblem) firstProblem = problem;
	};
	const std::size_t helperCount = threadsFor(count, costBytes) - 1;
	std::vector<std::thread> helpers;
	helpers.reserve(helperCount);
	// Where the system allows no more threads, those that started do the work.
	bool canStart = true;
	while(canStart && helpers.size() < helperCount) {
		canStart = !failureOf([&]() { helpers.emplace_back(takeShare); });
	}
	takeShare();
	for(std::thread& helper : helpers) helper.join();
	if(firstProblem) fail(firstProblem->message, firstProblem->exitCode);
}
