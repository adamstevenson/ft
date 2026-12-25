#pragma once

// The session a call belongs to. Its top process is the nearest ancestor that is Claude Code, so every shell,
// server and MCP tool the session started sits beneath it. Outside Claude it is the leader of the caller's
// session (the login shell, or what setsid made one), and failing that the caller's parent.
class callSession {
public:
	static long long rootPid();
};
