#pragma once
#include "ftSettings.h"
#include "mcpTool.h"
#include "text.h"

// What this server serves. The ft-backed tools are not written here: each tool's name, description, inputSchema and
// parameter translation come from ftSchema::tools(), derived from the commands' own spec(), so the CLI and this face
// cannot drift. Only the tools with no ft command behind them are defined here: ft_git, ft_run, ft_exec, ft_pipe,
// ft_each, ft_retry, ft_job and ft_rs.
class servedTools {
public:
	// The tools these settings leave out, without their ft_, for toolMentions::hide(): those that are off, and ft_rs
	// without a relay to hand its command to.
	static Strings leftOutBy(const ftSettings& settings);
	// Every tool that is not hidden.
	static toolTable table();
};
