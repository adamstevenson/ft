#pragma once
#include <string>
#include <vector>

// Where a symlink leads, hop by hop: each link with the target text it holds, then the final path,
// and whether the system finds something there. A relative target counts from the link's folder.
class linkChain {
public:
	// Linux gives up after so many links in one lookup (ELOOP), so a longer chain cannot resolve anyway.
	static constexpr std::size_t MOST_LINKS = 40;

	static linkChain of(const std::string& path);
	// The path itself, or the real path a symlink leads to; '' for a symlink that leads nowhere.
	static std::string followed(const std::string& path);

	bool isLink() const { return !hops.empty(); }
	bool resolves() const { return end == ending::found; }
	bool loops() const { return end == ending::loop; }
	bool isBroken() const { return end == ending::missing; }
	// Whether nobody can say if the target exists: it lies in a folder this user may not enter.
	bool isHidden() const { return end == ending::hidden; }
	// "which cannot be looked at (Permission denied)", of a hidden target.
	std::string hiddenWords() const { return "which cannot be looked at (" + obstacle + ")"; }
	// A /proc magic link (/proc/PID/fd/N, cwd, exe, root): its target text names no path that exists
	// ("/tmp/x (deleted)", "socket:[812]"), yet the kernel opens what the process holds.
	bool isMagic() const { return magic; }
	// "fd 6 of pid 4312", "the working folder of pid 4312": what a /proc magic link stands for.
	std::string magicWords() const;

	// Each link on the way, the path itself included, then the final path.
	std::vector<std::string> places() const;
	const std::string& finalPath() const { return final; }
	const std::string& firstTarget() const { return hops[0].target; }
	// The same on one line, for a text to read.
	std::string shownTarget() const;
	// "a -> b -> c": the first link as shown, then each target as its link holds it.
	std::string text() const;
	// "ok", "broken", "loop" or "no access": the state a record carries.
	std::string state() const;
	// "is a broken symlink to /data/gone.txt", "is a symlink loop: a -> b -> a" or "is a symlink to /data/keys, which
	// cannot be looked at (Permission denied)", after the link's path.
	std::string deadEndText() const;
	// " -> a.txt" after a listed link, " -> gone.txt (broken)" or " -> b (loop)" when nothing is found there.
	std::string arrow() const;
	// How the targets are written, since a relative one counts from the link's folder, not the caller's:
	// "absolute target", "relative target, read from the link's folder", or for a longer chain its counts.
	std::string targetWords() const;

private:
	enum class ending { found, missing, loop, hidden };

	struct hop {
		std::string link;
		std::string target;
	};

	std::vector<hop> hops;
	std::string final;
	ending end = ending::found;
	// Why a hidden target cannot be looked at, in the system's words.
	std::string obstacle;
	bool magic = false;

	void findEnd(const std::string& path);
};
