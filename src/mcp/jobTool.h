#pragma once
#include "ftResult.h"
#include "json.h"
#include "mcpTool.h"

struct backgroundJob;

// ft_job: programs that run in the background, such as a dev server or a long build, started, read and stopped across
// calls. Everything about a job is on disk (jobStore.h), so a restarted server still knows its jobs. stop goes through
// ft_kill, which never signals ft or the processes that called it.
class jobTool {
public:
	explicit jobTool(mcpTool::Handler kill) : kill(std::move(kill)) {}
	// The data holds raw tab-separated records, the files are the job logs.
	ftResult run(const Json& arguments) const;

private:
	mcpTool::Handler kill;

	ftResult stop(const backgroundJob& job, const Json& arguments) const;
};
