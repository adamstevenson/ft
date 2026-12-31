#include "argParser.h"
#include "byteStream.h"
#include "commands.h"
#include "editGuards.h"
#include "encodingFacts.h"
#include "fail.h"
#include "files.h"
#include "fileVersion.h"
#include "ftReport.h"
#include "ftSchema.h"
#include "givenFiles.h"
#include "linkChain.h"
#include "orderedMap.h"
#include "pathGlob.h"
#include "shownPath.h"
#include "skippedFolders.h"
#include "streamWriter.h"
#include "treeWalk.h"
#include "wording.h"

#include <cerrno>
#include <functional>
#include <ranges>
#include <set>

namespace {
	constexpr const char* USAGE = "usage: ft encoding [--to-utf8] [--to-lf] [--from <charset>] <path...>";
	// How a reader sees a bulky folder a walk passed over.
	constexpr const char* UNSEEN_HINT = "name a path inside it to check it";

	// Visits each file given, which is named, and each regular file under a folder given, which is not.
	void eachFile(const Strings& paths, treeWalk& walk,
			const std::function<void(const std::string& path, bool isNamed)>& visit) {
		for(const std::string& path : paths) {
			if(!files::isFolder(path)) {
				visit(path, true);
				continue;
			}
			walk.entries(path, [&visit](const walkedEntry& entry) {
				if(entry.isFile()) visit(entry.path(), false);
			});
		}
	}

	// Whether a file met in a walk was deleted since, or gave its name to something else.
	bool isGone(const std::string& path) {
		const std::optional<struct stat> found = files::linkStatus(path);
		if(!found) return errno == ENOENT || errno == ENOTDIR;
		return !S_ISREG(found->st_mode);
	}

	// Whether a file too large to be read whole is binary by its start, of which as much is read as of any other file.
	bool isLargeBinary(const std::string& path) {
		if(files::size(path) <= encodingFacts::SIZE_LIMIT || !encodingFacts::wideMarkOf(path).empty()) return false;
		const std::unique_ptr<byteStream> source = byteStream::ofFile(path);
		while(source && source->position() < encodingFacts::SIZE_LIMIT) {
			const std::string_view bytes = source->chunk();
			if(bytes.empty()) return false;
			if(bytes.find('\0') != text::npos) return true;
		}
		return false;
	}

	// The files met in folders that could not be judged, each with the reason, so that one ends no check of the others.
	class unjudgedFiles {
	public:
		bool empty() const { return reasons.empty(); }

		void add(const std::string& path, const std::string& message) {
			const std::string opening = "cannot read " + shownPath::of(path) + ": ";
			std::string reason = message;
			if(text::startsWith(message, opening)) reason = message.substr(opening.size());
			if(files::size(path) > encodingFacts::SIZE_LIMIT) reason = "over 64MB";
			reasons[path] = reason;
		}

		// "docs/key.txt (Permission denied), docs/all.log (over 64MB)".
		std::string listed() const {
			Strings described;
			for(const auto& [path, reason] : reasons) described.push_back(shownPath::of(path) + " (" + reason + ")");
			return briefList::of(described);
		}

		// "; 2 files could not be read" after a verdict, '' for none.
		std::string clause() const {
			if(reasons.empty()) return "";
			return "; " + quantity::of(reasons.size(), "file", "files") + " could not be read";
		}

	private:
		orderedMap<std::string, std::string> reasons;
	};

	// The facts of a file; nothing for one met in a folder that is gone since, or that is unjudged now. A named one that
	// cannot be judged ends the call.
	std::optional<encodingFacts> factsOf(const std::string& path, bool isNamed, unjudgedFiles& unjudged) {
		if(isNamed) return encodingFacts::ofFile(path);
		std::optional<encodingFacts> facts;
		const std::optional<ftError> failure = failureOf([&]() { facts = encodingFacts::ofFile(path); });
		if(!failure || isGone(path)) return facts;
		// One NUL byte has the facts of every binary file.
		if(isLargeBinary(path)) return encodingFacts::ofBytes(std::string(1, '\0'));
		unjudged.add(path, failure->message);
		return std::nullopt;
	}

	// Conversion to UTF-8 (BOM dropped) and to LF. Every file is judged and converted before any is written, so one that
	// is ambiguous or would lose characters refuses the call rather than leaving it half done. Of the files judged only
	// the new content of those that change is held.
	class encodingConversion {
	public:
		explicit encodingConversion(const flagValues& flags) : toUtf8(flags.has("--to-utf8")), toLf(flags.has("--to-lf")),
			from(flags.text("--from")) {}

		bool isAsked() const { return toUtf8 || toLf; }

		void judge(const std::string& path, bool isNamed) {
			// The file a link leads to is converted, and the link stays.
			const std::string target = linkChain::followed(path);
			// A file given in two spellings is converted once, by the first.
			const std::string place = files::resolved(target).value_or(target);
			if(places.contains(place)) return;
			const fileVersion read = fileVersion::of(target);
			const std::optional<encodingFacts> facts = factsOf(path, isNamed, unjudged);
			if(!facts) return;
			places.insert(place);
			if(facts->isBinary()) return;
			total++;
			noteUnclear(target, *facts);
			if(!isUnclear()) {
				convertedFile file = converted(target, *facts, read);
				if(!file.loss.empty()) losses.push_back(shownPath::of(target) + " (" + file.loss + ")");
				if(!file.changes.empty()) changed.push_back(std::move(file));
			}
			// Nothing will be written then.
			if(isUnclear() || !losses.empty()) changed.clear();
		}

		// Writes what judge() converted; unseen is what the walk did not see, for the answer that nothing is to be done.
		int apply(const std::string& unseen) const {
			refuseUnclear();
			if(!losses.empty()) fail("characters would be lost in " + briefList::of(losses) + "; nothing was converted");
			const std::string checked = quantity::of(total, "file", "files");
			if(changed.empty()) return ftReport::noResult("nothing to convert in " + checked + unseen);
			for(const convertedFile& file : changed) editGuards::requireWritable(file.path);
			return write(changed, checked);
		}

	private:
		struct convertedFile {
			std::string path;
			// Taken before the file was read.
			fileVersion read;
			std::string bytes;
			Strings changes;
			std::string loss;
		};

		bool toUtf8;
		bool toLf;
		std::string from;
		// The files judged, by their paths without links.
		std::set<std::string> places;
		long long total = 0;
		std::vector<convertedFile> changed;
		Strings losses;
		unjudgedFiles unjudged;
		// The files whose charset is a guess, and those whose line endings cannot be changed alone.
		Strings guessed;
		Strings wide;

		// Stops at the first file that cannot be written, and reports those that were.
		static int write(const std::vector<convertedFile>& changed, const std::string& checked) {
			Strings written;
			std::optional<ftError> failure;
			for(const convertedFile& file : changed) {
				failure = failureOf([&]() { ftReport::note(streamWriter::rewrite(file.path, file.bytes, file.read)); });
				if(failure) break;
				written.push_back(file.path);
			}
			if(written.empty()) fail(failure->message, failure->exitCode);
			const std::size_t count = written.size();
			std::string verdict = "rewrote " + briefList::ofPaths(written) + " on disk: converted "
				+ std::to_string(count) + " of " + checked;
			if(failure) verdict += "; " + untouchedFrom(changed, count) + ": " + failure->message;
			ftReport::verdict(verdict);
			for(const convertedFile& file : changed | std::views::take(count)) {
				const std::string shown = shownPath::of(file.path);
				const std::string changes = text::join(", ", file.changes);
				ftReport::row(shown + ": " + changes + "\n", shown + "\t" + changes + "\n");
				ftReport::file(file.path);
			}
			if(failure) return FT_ERROR;
			return FT_OK;
		}

		// "b.txt and c.txt are as they were".
		static std::string untouchedFrom(const std::vector<convertedFile>& changed, std::size_t first) {
			Strings paths;
			for(const convertedFile& file : changed | std::views::drop(first)) paths.push_back(file.path);
			if(paths.size() == 1) return briefList::ofPaths(paths) + " is as it was";
			return briefList::ofPaths(paths) + " are as they were";
		}

		void noteUnclear(const std::string& path, const encodingFacts& facts) {
			if(toUtf8 && facts.isGuess() && from.empty()) guessed.push_back(shownPath::of(path) + " (" + facts.charset() + ")");
			if(toUtf8 || !facts.isWide()) return;
			wide.push_back(shownPath::of(path) + " is " + facts.charset()
				+ ", so changing its line endings needs to_utf8 too");
		}

		bool isUnclear() const { return !unjudged.empty() || !guessed.empty() || !wide.empty(); }

		void refuseUnclear() const {
			Strings refusals;
			if(!unjudged.empty()) refusals.push_back("cannot read " + unjudged.listed());
			refusals.insert(refusals.end(), wide.begin(), wide.end());
			if(!guessed.empty()) {
				refusals.push_back("the charset is a guess for " + briefList::of(guessed) + ". " + encodingFacts::READ_AS_IT_IS
					+ ". to_utf8 rewrites the file on disk; to do that, pass from (latin1, windows-1252, ...)");
			}
			if(!refusals.empty()) fail(text::join("; ", refusals) + "; nothing was converted");
		}

		convertedFile converted(const std::string& path, const encodingFacts& facts, const fileVersion& read) const {
			convertedFile file{path, read, facts.bytes(), {}, ""};
			if(toUtf8) {
				encodingFacts::conversion utf8 = facts.toUtf8(from);
				file.bytes = std::move(utf8.bytes);
				file.loss = utf8.loss;
				if(!utf8.change.empty()) file.changes.push_back(utf8.change);
			}
			if(toLf) changeToLf(file);
			return file;
		}

		// CRLF becomes LF; lone CRs too, in a file that uses nothing else.
		static void changeToLf(convertedFile& file) {
			long long lines = 0;
			file.bytes = text::replace("\r\n", "\n", file.bytes, &lines);
			if(lines > 0) {
				file.changes.push_back("CRLF to LF (" + quantity::of(lines, "line", "lines") + ")");
				return;
			}
			if(text::contains(file.bytes, "\n")) return;
			file.bytes = text::replace("\r", "\n", file.bytes, &lines);
			if(lines > 0) file.changes.push_back("CR to LF (" + quantity::of(lines, "line", "lines") + ")");
		}
	};

	// What the report says of one file, kept in place of its content.
	struct checkedFile {
		std::string described;
		std::string record;
		Strings problems;
		bool isBinary = false;
	};

	void report(const orderedMap<std::string, checkedFile>& checked, const unjudgedFiles& unjudged) {
		Strings attention;
		long long binary = 0;
		for(const auto& [path, file] : checked) {
			if(file.isBinary) binary++;
			if(!file.problems.empty()) attention.push_back(shownPath::of(path) + " (" + text::join(", ", file.problems) + ")");
		}
		std::string verdict = "checked " + quantity::of(checked.size(), "file", "files");
		if(attention.empty()) {
			verdict += "; none needs attention";
		} else {
			verdict += "; " + std::to_string(attention.size()) + " need attention: " + briefList::of(attention);
		}
		if(binary > 0) verdict += "; " + quantity::of(binary, "binary file", "binary files") + " skipped";
		ftReport::verdict(verdict + unjudged.clause());
		for(const auto& [path, file] : checked) {
			const std::string shown = shownPath::of(path);
			ftReport::row(shown + ": " + file.described + "\n", shown + "\t" + file.record + "\n");
			ftReport::file(path);
		}
		if(!unjudged.empty()) ftReport::note("not checked: " + unjudged.listed());
	}

	int convert(encodingConversion& conversion, const Strings& paths, treeWalk& walk,
			const caseMisses& globCaseMisses) {
		eachFile(paths, walk, [&conversion](const std::string& path, bool isNamed) { conversion.judge(path, isNamed); });
		const int exit = conversion.apply(walk.unseenWords(UNSEEN_HINT));
		// That nothing is to be converted is the whole reply, and takes no note.
		if(exit == FT_NO_MATCH) return exit;
		if(exit == FT_OK) globCaseMisses.writeNote(pathGlob::caseSelector(globCaseMisses));
		walk.notes(UNSEEN_HINT);
		return exit;
	}

	class encodingCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};
}

commands::Made commands::encoding() {
	return std::make_unique<encodingCommand>();
}

std::string encodingCommand::name() const {
	return "encoding";
}

std::string encodingCommand::summary() const {
	return "report charset, BOM, line endings, indentation and hidden characters; convert on request";
}

std::string encodingCommand::helpText() const {
	return std::string(USAGE) + "\n\n"
		"Per file: the charset (ASCII, UTF-8, UTF-16 by its BOM, or Latin-1 / Windows-1252 as a guess\n"
		"with the first byte that is not UTF-8), the BOM, line endings with counts, the final newline,\n"
		"tab or space indentation, and hidden characters with their line:column. A folder is walked\n"
		"for its files, less .git, node_modules and vendor; binary files and symlinks are skipped. A\n"
		"text over 64MB or a file that cannot be read is named there, and refuses a conversion.\n"
		"--to-utf8 and --to-lf convert in place, and say what changed; a guessed charset is refused\n"
		"without --from, and so is a file with a byte that is no character of its charset. Then\n"
		"nothing is converted.\n\n"
		+ argParser::optionsHelp(spec());
}

Json encodingCommand::spec() const {
	return Json::object({
		{"tool", "encoding"},
		{"input", "files"},
		{"data", "path, charset, line endings, BOM, final newline, indentation, hidden characters"},
		{"examples", Json::list({Json::object({{"args", Json::list({"{dir}/latin1.txt", "{dir}/notes.txt"})},
			{"expect", "result"}})})},
		{"description", "Per file (file -i, cat -A, dos2unix): charset, BOM, line endings, "
			"final newline, indentation, hidden characters at line:column. "
			"to_utf8 / to_lf convert in place; a guessed charset needs from."},
		{"records", true},
		{"okExits", Json::list({FT_OK, FT_NO_MATCH})},
		{"params", Json::object({
			{"files", sharedParams::param("files", Json::object({{"cli", "positional"}, {"path", true}, {"required", true}}))},
			{"to_utf8", Json::object({{"type", "boolean"}, {"cli", "--to-utf8"},
				{"description", "Rewrite the file as UTF-8, no BOM"}})},
			{"to_lf", Json::object({{"type", "boolean"}, {"cli", "--to-lf"}, {"terse", true},
				{"description", "Rewrite it with LF endings"}})},
			{"from", Json::object({{"type", "string"}, {"cli", "--from"}, {"placeholder", "charset"},
				{"description", "The charset a guessed file is in, e.g. latin1"}})},
		})},
	});
}

int encodingCommand::run(const Strings& arguments) {
	const parsedArguments parsed = argParser::parseSpec(spec(), arguments);
	caseMisses globCaseMisses;
	const Strings paths = givenFiles::expandInto(parsed.positional, globCaseMisses);
	if(paths.empty()) fail(USAGE);
	if(parsed.flags.has("--from") && !parsed.flags.has("--to-utf8")) {
		fail("from names the charset to convert from, so it needs to_utf8");
	}
	treeWalk walk(skippedFolders::BULKY);
	encodingConversion conversion(parsed.flags);
	if(conversion.isAsked()) return convert(conversion, paths, walk, globCaseMisses);
	orderedMap<std::string, checkedFile> checked;
	unjudgedFiles unjudged;
	eachFile(paths, walk, [&](const std::string& path, bool isNamed) {
		const std::optional<encodingFacts> facts = factsOf(path, isNamed, unjudged);
		if(facts) checked[path] = {facts->described(), facts->record(), facts->problems(), facts->isBinary()};
	});
	report(checked, unjudged);
	globCaseMisses.writeNote(pathGlob::caseSelector(globCaseMisses));
	walk.notes(UNSEEN_HINT);
	return FT_OK;
}
