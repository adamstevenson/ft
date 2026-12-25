#include "fileDigests.h"

#include "files.h"
#include "hash.h"
#include "parallelWork.h"

namespace {
	fileDigest digestOf(const digestJob& job) {
		if(const auto hex = hash::ofFile(job.path, job.algorithm)) return {*hex, ""};
		return {"", files::lastProblem()};
	}
}

std::vector<fileDigest> fileDigests::of(const std::vector<digestJob>& jobs) {
	std::vector<fileDigest> digests(jobs.size());
	long long cost = 0;
	for(const digestJob& job : jobs) cost += job.size + parallelWork::FILE_COST_BYTES;
	parallelWork::each(jobs.size(), cost, [&](std::size_t index) {
		digests[index] = digestOf(jobs[index]);
		return true;
	});
	return digests;
}
