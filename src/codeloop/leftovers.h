#pragma once

// The processes a run leaves behind when what started them has ended: a server the tests put in the background, a job
// of ft_job. While this lives they become children of this program, and they are stopped with it. Only Linux has this;
// elsewhere they are not found.
class leftovers {
public:
	leftovers();
	~leftovers();
	leftovers(const leftovers&) = delete;
	leftovers& operator=(const leftovers&) = delete;
};
