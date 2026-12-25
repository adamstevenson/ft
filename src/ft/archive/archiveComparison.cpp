#include "archiveComparison.h"

#include "archiveKind.h"
#include "fail.h"
#include "fileAttributes.h"
#include "ftReport.h"
#include "hash.h"
#include "heldNames.h"
#include "shownPath.h"
#include "standingEntries.h"
#include "wording.h"

#include <array>
#include <map>
#include <unordered_map>

namespace {
	using kind = archiveEntry::kind;

	struct kindWords {
		kind type;
		const char* name;
		const char* singular;
		const char* plural;
	};

	// In the order listed. A hard link stands as a file here.
	constexpr std::array<kindWords, 4> KINDS = {{
		{kind::file, "file", "file", "files"},
		{kind::link, "link", "link", "links"},
		{kind::folder, "folder", "folder", "folders"},
		{kind::special, "special", "special entry (content not compared)", "special entries (content not compared)"},
	}};

	// In the order listed.
	enum class difference { none, content, type, mode, target, onlyInSecond, onlyInFirst };

	// Each as a row's data says it after the member's kind.
	constexpr std::array<std::pair<difference, const char*>, 6> DIFFERENCES = {{
		{difference::content, "content changed"},
		{difference::type, "type changed"},
		{difference::mode, "mode changed"},
		{difference::target, "target changed"},
		{difference::onlyInSecond, "only in second"},
		{difference::onlyInFirst, "only in first"},
	}};

	using kindCounts = std::map<kind, long long>;

	// "9 files, 1 link", in the order of KINDS.
	std::string countWords(const kindCounts& counts) {
		Strings texts;
		for(const kindWords& words : KINDS) {
			const auto counted = counts.find(words.type);
			if(counted != counts.end()) texts.push_back(quantity::of(counted->second, words.singular, words.plural));
		}
		if(texts.empty()) return "nothing";
		return text::join(", ", texts);
	}

	std::string singularOf(kind type) {
		for(const kindWords& words : KINDS) {
			if(words.type == type) return words.singular;
		}
		return "";
	}

	struct archivedMember {
		archiveEntry entry;
		// Of a file's bytes, '' for anything else.
		std::string hash;
	};

	// One side of a comparison: an archive's members by name, a file's with a hash of its bytes. A hard link stands as
	// the file it names, since which of two names is the link is only the packing order.
	class archiveSide {
	public:
		using namedMembers = orderedMap<std::string, archivedMember>;

		explicit archiveSide(const std::string& archive) : shownName(shownPath::of(archive)) {
			const std::unique_ptr<archiveReader> reader = archiveKind::reader(archive);
			const archiveEntries entries = reader->entries();
			const standingEntries standing(entries);
			fileHashes hashes;
			reader->eachFileOf(entries, [&](std::size_t index, byteStream& content) {
				hashes[index] = hashOf(entries[index], content);
			});
			for(std::size_t index = 0; index < entries.size(); index++) {
				if(!standing.isReplaced(index)) keepMember(entries[index], standing.contentOf(index), hashes);
			}
		}

		const std::string& shown() const { return shownName; }
		const namedMembers& members() const { return held; }

		// The one folder everything in the archive is under, or ''.
		std::string topFolder() const {
			std::string only;
			for(const auto& [name, member] : held) {
				const std::size_t slash = name.find('/');
				if(slash == text::npos && member.entry.type != kind::folder) return "";
				const std::string top = name.substr(0, slash);
				if(top.empty() || (!only.empty() && top != only)) return "";
				only = top;
			}
			return only;
		}

		// Names every member relative to the top folder, which is then no member itself.
		void dropTopFolder() {
			const std::size_t insideFrom = topFolder().size() + 1;
			namedMembers inside;
			for(auto& [name, member] : held) {
				if(name.size() <= insideFrom) continue;
				member.entry.name = name.substr(insideFrom);
				inside[member.entry.name] = member;
			}
			held = std::move(inside);
		}

		heldNames names() const {
			heldNames names;
			for(const auto& [name, member] : held) names.add(member.entry);
			return names;
		}

	private:
		// The index of a file entry => the hash of its content.
		using fileHashes = std::unordered_map<std::size_t, std::string>;

		std::string shownName;
		namedMembers held;

		std::string hashOf(const archiveEntry& entry, byteStream& content) const {
			hash::digest digest("sha256");
			for(std::string_view bytes = content.chunk(); !bytes.empty(); bytes = content.chunk()) digest.add(bytes);
			if(content.position() != entry.size) {
				fail("cannot read all of " + entry.name + " in " + shownName + ": "
					+ std::to_string(content.position()) + " of " + std::to_string(entry.size) + " bytes");
			}
			return digest.hex();
		}

		// contentAt is the file entry whose bytes a file or hard link has, when the archive holds it.
		void keepMember(const archiveEntry& entry, const std::optional<std::size_t>& contentAt,
				const fileHashes& hashes) {
			if(entry.name.empty()) return;
			if(!entry.targetProblem.empty()) {
				fail("cannot read where " + entry.name + " in " + shownName + " leads: " + entry.targetProblem);
			}
			archivedMember member{entry, ""};
			if(entry.type == kind::hardlink) {
				member.hash = "a hard link to " + entry.linkedName();
				member.entry.type = kind::file;
			}
			if(contentAt) member.hash = hashes.at(*contentAt);
			held[entry.name] = member;
		}
	};

	// A link's own mode means nothing, and an archive that records no mode has none to differ.
	bool modesDiffer(const archiveEntry& old, const archiveEntry& now) {
		if(old.type == kind::link || !old.recordedMode || !now.recordedMode) return false;
		return old.recordedMode != now.recordedMode;
	}

	difference differenceOf(const archivedMember& old, const archivedMember& now) {
		if(old.entry.type != now.entry.type) return difference::type;
		if(old.hash != now.hash) return difference::content;
		if(old.entry.type == kind::link && old.entry.target != now.entry.target) return difference::target;
		if(modesDiffer(old.entry, now.entry)) return difference::mode;
		return difference::none;
	}

	std::string targetShown(const archiveEntry& entry) {
		if(entry.type != kind::link) return "";
		return " -> " + entry.target;
	}

	std::string changeShown(difference change, const archiveEntry& old, const archiveEntry& now) {
		const std::string modes = fileAttributes::permissions(static_cast<mode_t>(old.recordedMode.value_or(0))) + " → "
			+ fileAttributes::permissions(static_cast<mode_t>(now.recordedMode.value_or(0)));
		if(change == difference::mode) return "  " + modes;
		if(change == difference::target) return "  -> " + old.target + ", now -> " + now.target;
		if(change == difference::type) return "  now a " + singularOf(now.type) + targetShown(now);
		if(modesDiffer(old, now)) return "  (mode too: " + modes + ")";
		return "";
	}

	class comparison {
	public:
		comparison(const std::string& archive, const std::string& against) : first(archive), second(against) {
			leaveOutTopFolders();
			for(const auto& [name, old] : first.members()) {
				const archivedMember* now = second.members().find(name);
				if(now != nullptr) weigh(old, *now);
			}
			findOnlyIn(second, first, difference::onlyInSecond);
			findOnlyIn(first, second, difference::onlyInFirst);
		}

		int report(long long limit) const {
			const std::string names = first.shown() + " and " + second.shown();
			if(found.empty()) {
				std::string under;
				if(!topFolders.empty()) under = " (under " + topFolders + ")";
				return ftReport::noResult(names + " hold the same: " + countWords(unchanged) + ", all unchanged"
					+ under);
			}
			ftReport::verdict(names + " differ: " + text::join("; ", differenceCounts())
				+ "; unchanged: " + countWords(unchanged));
			if(!topFolders.empty()) ftReport::label("paths are relative to " + topFolders + "\n");
			listDifferences(limit);
			return FT_OK;
		}

	private:
		// A member's name as listed => what its row adds to the name, in byte order.
		using changedNames = std::map<std::string, std::string>;

		archiveSide first;
		archiveSide second;
		// "the top folders app-1/ and app-2/" when the paths leave them out, else ''.
		std::string topFolders;
		std::map<difference, std::map<kind, changedNames>> found;
		// How many are the same on both sides.
		kindCounts unchanged;

		// A release usually wraps everything in a folder named for its version, which would make every path differ.
		void leaveOutTopFolders() {
			const std::string firstTop = first.topFolder();
			const std::string secondTop = second.topFolder();
			if(firstTop.empty() || secondTop.empty() || firstTop == secondTop) return;
			first.dropTopFolder();
			second.dropTopFolder();
			topFolders = shownPath::onOneLine("the top folders " + firstTop + "/ and " + secondTop + "/");
		}

		void weigh(const archivedMember& old, const archivedMember& now) {
			const difference change = differenceOf(old, now);
			if(change == difference::none) {
				unchanged[old.entry.type]++;
			} else {
				add(change, old.entry, changeShown(change, old.entry, now.entry));
			}
		}

		// A folder the other side lacks but holds something in is on both sides.
		void findOnlyIn(const archiveSide& side, const archiveSide& other, difference where) {
			const heldNames heldByOther = other.names();
			for(const auto& [name, member] : side.members()) {
				if(other.members().has(name)) continue;
				if(member.entry.type == kind::folder && heldByOther.contains(name)) {
					unchanged[kind::folder]++;
					continue;
				}
				add(where, member.entry, targetShown(member.entry));
			}
		}

		void add(difference change, const archiveEntry& entry, const std::string& shown) {
			found[change][entry.type][entry.listedName()] = shown;
		}

		// "2 files whose content changed", "3 files, 1 link only in b.zip".
		Strings differenceCounts() const {
			Strings texts;
			for(const auto& [change, kinds] : found) {
				kindCounts counts;
				for(const auto& [type, names] : kinds) counts[type] = static_cast<long long>(names.size());
				texts.push_back(countWords(counts) + " " + described(change));
			}
			return texts;
		}

		std::string described(difference change) const {
			if(change == difference::onlyInFirst) return "only in " + first.shown();
			if(change == difference::onlyInSecond) return "only in " + second.shown();
			if(change == difference::mode) return "whose mode alone changed";
			return std::string("whose ") + dataWords(change);
		}

		static const char* dataWords(difference change) {
			for(const auto& [listed, words] : DIFFERENCES) {
				if(listed == change) return words;
			}
			return "";
		}

		void listDifferences(long long limit) const {
			long long total = 0;
			for(const auto& [change, kinds] : found) {
				for(const kindWords& words : KINDS) {
					const auto names = kinds.find(words.type);
					if(names == kinds.end()) continue;
					if(total < limit) listSection(change, words, names->second, limit - total);
					total += static_cast<long long>(names->second.size());
				}
			}
			if(total <= limit) return;
			ftReport::note(quantity::of(total - limit, "more difference", "more differences")
				+ "; pass limit to list them");
		}

		void listSection(difference change, const kindWords& words, const changedNames& names, long long room) const {
			const std::string counted = quantity::of(names.size(), words.singular, words.plural);
			ftReport::label(counted + " " + described(change) + ":\n");
			const std::string state = std::string(words.name) + " " + dataWords(change);
			for(const auto& [name, shown] : names) {
				if(room == 0) return;
				room--;
				ftReport::row("  " + shownPath::onOneLine(name + shown) + "\n", name + "\t" + state + "\n");
			}
		}
	};
}

int archiveComparison::emit(const std::string& archive, const std::string& against, long long limit) {
	return comparison(archive, against).report(limit);
}
