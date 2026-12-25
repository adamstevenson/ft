#include "argParser.h"
#include "commands.h"
#include "diskSpace.h"
#include "fail.h"
#include "files.h"
#include "ftReport.h"
#include "givenPath.h"
#include "mountTable.h"
#include "openFiles.h"
#include "shownPath.h"
#include "toolMentions.h"
#include "wording.h"

#include <algorithm>
#include <map>
#include <unordered_set>

namespace {
	// A filesystem past this share used is called out: writes start failing soon after.
	constexpr long long NEARLY_FULL = 90;
	// Less than this held by deleted files explains no full disk, so it is not said.
	constexpr long long DELETED_FLOOR = 1048576;

	struct filesystem {
		mountTable::mount mount;
		diskSpace space;
		dev_t device = 0;
		// Other points it is mounted at.
		long long also = 0;
	};

	using Filesystems = std::vector<filesystem>;

	class dfCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};

	// Nothing when its size cannot be read, or it has none.
	std::optional<filesystem> mountedAt(const mountTable::mount& mount) {
		const std::optional<struct stat> status = files::status(mount.point);
		const std::optional<diskSpace> space = diskSpace::of(mount.point);
		if(!status || !space) return std::nullopt;
		return filesystem{.mount = mount, .space = *space, .device = status->st_dev};
	}

	std::string percentOf(const filesystem& row) {
		return std::to_string(row.space.percentUsed()) + "%";
	}

	// A folder names a filesystem better than a single bind-mounted file such as /etc/hosts, and a
	// shorter folder better than a deeper one.
	bool namesBetter(const std::string& point, const std::string& current) {
		const bool isFolder = files::isFolder(point);
		if(isFolder != files::isFolder(current)) return isFolder;
		return point.size() < current.size();
	}

	// One row per device: a container mounts one disk at many points, and each would repeat the same
	// numbers, so they fold into one row, named by the best mount point, and are counted.
	Filesystems folded(const std::vector<mountTable::mount>& mounts) {
		orderedMap<dev_t, filesystem> rows;
		for(const mountTable::mount& mount : mounts) {
			std::optional<filesystem> row = mountedAt(mount);
			if(!row) continue;
			if(const filesystem* known = rows.find(row->device)) {
				row->also = known->also + 1;
				if(!namesBetter(mount.point, known->mount.point)) row->mount = known->mount;
			}
			rows[row->device] = *row;
		}
		return rows.values();
	}

	// The filesystems some paths are on: a row for each device, at the mount point met first.
	class askedFilesystems {
	public:
		void add(const filesystem& row) {
			if(!points.insert(row.mount.point).second) return;
			if(rows.has(row.device)) {
				rows[row.device].also++;
			} else {
				rows[row.device] = row;
			}
		}

		Filesystems listed() const { return rows.values(); }

	private:
		orderedMap<dev_t, filesystem> rows;
		std::unordered_set<std::string> points;
	};

	const Strings HEADINGS = {"MOUNT", "TYPE", "SIZE", "USED", "FREE", "USE%", "DEVICE"};

	// A cell for each heading, the first in a column of this width.
	std::string tableLine(const Strings& cells, std::size_t width) {
		return text::padRight(cells[0], width) + text::format("  %-8s  %8s  %8s  %8s  %4s  ", cells[1].c_str(),
			cells[2].c_str(), cells[3].c_str(), cells[4].c_str(), cells[5].c_str()) + cells[6] + "\n";
	}

	void printTable(const Filesystems& rows) {
		std::size_t width = HEADINGS[0].size();
		for(const filesystem& row : rows) width = std::max(width, row.mount.point.size());
		ftReport::label(tableLine(HEADINGS, width));
		for(const filesystem& row : rows) {
			std::string device = row.mount.device;
			if(row.also > 0) device += " (+" + quantity::of(row.also, "more mount point", "more mount points") + ")";
			const diskSpace& space = row.space;
			const std::string shown = tableLine({row.mount.point, row.mount.type, byteSize::label(space.size),
				byteSize::label(space.used), byteSize::label(space.free), percentOf(row), device}, width);
			ftReport::row(shown, row.mount.point + "\t" + std::to_string(space.size) + "\t" + std::to_string(space.used)
				+ "\t" + std::to_string(space.free) + "\t" + std::to_string(space.percentUsed()) + "\n");
		}
	}

	// "3.5MB of the used space on / is held by deleted files still open": space no file name accounts for,
	// freed only when its holders close it.
	void deletedNotes(const Filesystems& rows) {
		std::map<dev_t, std::vector<openHandle>> byDevice;
		for(const openHandle& handle : openFiles::scan().deleted(pathScope::under({}))) {
			const std::optional<struct stat> status = files::status(mountTable::holding(handle.original).point);
			if(status) byDevice[status->st_dev].push_back(handle);
		}
		for(const filesystem& row : rows) {
			const long long bytes = openFiles::keptBytes(byDevice[row.device]);
			if(bytes < DELETED_FLOOR) continue;
			ftReport::note(byteSize::label(bytes) + " of the used space on " + row.mount.point
				+ " is held by deleted files still open" + toolMentions::advice(" (ft_ps deleted=true)"));
		}
	}

	int listAll() {
		const Filesystems rows = folded(mountTable::real());
		if(rows.empty()) return ftReport::noResult("no mounted filesystem has a size that can be read");
		const filesystem& fullest = *std::max_element(rows.begin(), rows.end(),
			[](const filesystem& left, const filesystem& right) {
				return left.space.percentUsed() < right.space.percentUsed();
			});
		std::string sentence = quantity::of(rows.size(), "filesystem", "filesystems")
			+ "; the fullest is " + fullest.mount.point + " at " + percentOf(fullest) + " used ("
			+ byteSize::label(fullest.space.free) + " free)";
		if(fullest.space.percentUsed() >= NEARLY_FULL) sentence += ", nearly full";
		ftReport::verdict(sentence);
		printTable(rows);
		deletedNotes(rows);
		return FT_OK;
	}

	// One path is answered in the verdict; several get a sentence each under a count.
	int listHolding(const Strings& paths) {
		askedFilesystems asked;
		Strings sentences;
		for(const std::string& path : paths) {
			const mountTable::mount mount = mountTable::holding(path);
			const std::string where = shownPath::of(path) + " is on " + mount.point + " (" + mount.type + ")";
			const std::optional<filesystem> row = mountedAt(mount);
			if(!row) {
				sentences.push_back(where + ", whose size cannot be read");
				continue;
			}
			sentences.push_back(where + ": " + byteSize::label(row->space.free) + " free of "
				+ byteSize::label(row->space.size) + ", " + percentOf(*row) + " used");
			asked.add(*row);
		}
		const Filesystems rows = asked.listed();
		if(sentences.size() == 1) {
			ftReport::verdict(sentences[0]);
		} else {
			ftReport::verdict(quantity::of(paths.size(), "path", "paths") + " on "
				+ quantity::of(rows.size(), "filesystem", "filesystems"));
			for(const std::string& sentence : sentences) ftReport::label(sentence + "\n");
		}
		printTable(rows);
		deletedNotes(rows);
		return FT_OK;
	}

	std::string needSentence(long long need, const std::string& spelled, const filesystem& row) {
		const std::string free = byteSize::label(row.space.free) + " free, ";
		if(need > row.space.free) {
			const std::string missing = byteSize::label(need - row.space.free);
			return spelled + " does not fit on " + row.mount.point + ": " + free + missing + " short";
		}
		const std::string fits = spelled + " fits on " + row.mount.point + " (" + free + percentOf(row) + " used)";
		const long long after = row.space.percentUsed(need);
		if(after < NEARLY_FULL) return fits;
		return fits + ", but leaves it " + std::to_string(after) + "% full";
	}

	// Exit 2 when it does not fit somewhere. One path is answered in the verdict.
	int answerNeed(long long need, const std::string& spelled, const Strings& paths) {
		struct answer {
			std::string sentence;
			std::string record;
		};
		std::vector<answer> answers;
		askedFilesystems asked;
		std::size_t fitting = 0;
		for(const std::string& path : paths) {
			const mountTable::mount mount = mountTable::holding(path);
			const std::optional<filesystem> row = mountedAt(mount);
			if(!row) fail("cannot read the size of " + mount.point + ", which holds " + shownPath::of(path));
			std::string fits = "short";
			if(need <= row->space.free) {
				fits = "fits";
				fitting++;
			}
			asked.add(*row);
			answers.push_back({needSentence(need, spelled, *row),
				mount.point + "\t" + std::to_string(row->space.free) + "\t" + fits + "\n"});
		}
		if(answers.size() == 1) {
			ftReport::verdict(answers[0].sentence);
			ftReport::row("", answers[0].record);
		} else {
			ftReport::verdict(spelled + " fits at " + std::to_string(fitting)
				+ " of " + std::to_string(answers.size()) + " paths");
			for(const answer& each : answers) ftReport::row(each.sentence + "\n", each.record);
		}
		deletedNotes(asked.listed());
		if(fitting < answers.size()) return FT_NO_MATCH;
		return FT_OK;
	}
}

commands::Made commands::df() {
	return std::make_unique<dfCommand>();
}

std::string dfCommand::name() const {
	return "df";
}

std::string dfCommand::summary() const {
	return "free space per filesystem, or on the one holding a path, and whether a size fits";
}

std::string dfCommand::helpText() const {
	return "usage: ft df [--need <size>] [path...]\n\n"
		"Lists each mounted filesystem from /proc/mounts, pseudo filesystems left out and bind mounts\n"
		"of one device folded into one row: size, used, free (what you can write) and use%. With paths,\n"
		"only the mounts holding them; --need answers whether that size fits there (exit 2 if not).\n\n"
		+ argParser::optionsHelp(spec());
}

Json dfCommand::spec() const {
	return Json::object({
		{"tool", "df"},
		{"input", "paths"},
		{"data", "mount, size, used, free, percent used; with need: mount, free, fits or short"},
		{"examples", Json::list({Json::object({{"args", Strings{"{dir}"}}, {"expect", "result"}})})},
		{"description", "Free space per filesystem (df -h), the fullest named first. paths shows the mounts holding"
			" them; need=\"500M\" says whether it fits (exit 2 if not)."},
		{"params", Json::object({
			{"paths", Json::object({{"type", "array"}, {"cli", "positional"}, {"path", true},
				{"description", "Only the mounts holding these"}})},
			{"need", Json::object({{"type", "string"}, {"cli", "--need"}, {"placeholder", "size"},
				{"description", "A size (500M, 2G): does it fit there?"}})},
		})},
		{"okExits", Json::list({FT_OK, FT_NO_MATCH})},
		{"records", true},
	});
}

int dfCommand::run(const Strings& arguments) {
	const parsedArguments parsed = argParser::parseSpec(spec(), arguments);
	Strings paths;
	for(const std::string& given : parsed.positional) paths.push_back(givenPath::existing(given));
	if(parsed.flags.has("--need")) {
		const std::string given = parsed.flags.text("--need");
		const long long need = byteSize::parse(given, "--need");
		if(paths.empty()) fail("--need needs a path: the folder you mean to write to");
		return answerNeed(need, byteSize::spelled(given), paths);
	}
	if(!paths.empty()) return listHolding(paths);
	return listAll();
}
