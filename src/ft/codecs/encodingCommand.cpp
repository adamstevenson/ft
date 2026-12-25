#include "argParser.h"
#include "commands.h"
#include "editGuards.h"
#include "encodingFacts.h"
#include "fail.h"
#include "files.h"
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

#include <functional>
#include <ranges>

namespace {
	constexpr const char* USAGE = "usage: ft encoding [--to-utf8] [--to-lf] [--from <charset>] <path...>";
	// How a reader sees a bulky folder a walk passed over.
	constexpr const char* UNSEEN_HINT = "name a path inside it to check it";

	// Reads each file given, and each regular file under a folder given.
	void eachFile(const Strings& paths, treeWalk& walk,
			const std::function<void(const std::string& path, encodingFacts facts)>& visit) {
		for(const std::string& path : paths) {
			if(!files::isFolder(path)) {
				visit(path, encodingFacts::ofFile(path));
				continue;
			}
			walk.entries(path, [&visit](const walkedEntry& entry) {
				if(entry.isFile()) visit(entry.path(), encodingFacts::ofFile(entry.path()));
			});
		}
	}

	// Conversion to UTF-8 (BOM dropped) and to LF. Every file is converted before any is written, so one that is ambiguous
	// or would lose characters refuses the call rather than leaving it half done.
	class encodingConversion {
	public:
		explicit encodingConversion(const flagValues& flags) : toUtf8(flags.has("--to-utf8")), toLf(flags.has("--to-lf")),
			from(flags.text("--from")) {}

		bool isAsked() const { return toUtf8 || toLf; }

		int applyTo(const orderedMap<std::string, encodingFacts>& factsByPath) const {
			refuseUnclear(factsByPath);
			long long total = 0;
			std::vector<convertedFile> changed;
			Strings losses;
			for(const auto& [path, facts] : factsByPath) {
				if(facts.isBinary()) continue;
				total++;
				convertedFile file = converted(path, facts);
				if(!file.loss.empty()) losses.push_back(shownPath::of(path) + " (" + file.loss + ")");
				if(!file.changes.empty()) changed.push_back(std::move(file));
			}
			if(!losses.empty()) fail("characters would be lost in " + briefList::of(losses) + "; nothing was converted");
			const std::string checked = quantity::of(total, "file", "files");
			if(changed.empty()) return ftReport::noResult("nothing to convert in " + checked);
			for(const convertedFile& file : changed) editGuards::requireWritable(file.path);
			return write(changed, checked);
		}

	private:
		struct convertedFile {
			std::string path;
			std::string bytes;
			Strings changes;
			std::string loss;
		};

		bool toUtf8;
		bool toLf;
		std::string from;

		// Stops at the first file that cannot be written, and reports those that were.
		static int write(const std::vector<convertedFile>& changed, const std::string& checked) {
			Strings written;
			std::optional<ftError> failure;
			for(const convertedFile& file : changed) {
				failure = failureOf([&]() { ftReport::note(streamWriter::rewrite(file.path, file.bytes)); });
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

		void refuseUnclear(const orderedMap<std::string, encodingFacts>& factsByPath) const {
			Strings guessed;
			Strings refusals;
			for(const auto& [path, facts] : factsByPath) {
				if(toUtf8 && facts.isGuess() && from.empty()) guessed.push_back(shownPath::of(path) + " (" + facts.charset() + ")");
				if(toUtf8 || !facts.isWide()) continue;
				refusals.push_back(shownPath::of(path) + " is " + facts.charset()
					+ ", so changing its line endings needs to_utf8 too");
			}
			if(!guessed.empty()) {
				refusals.push_back("the charset is a guess for " + briefList::of(guessed) + ". " + encodingFacts::READ_AS_IT_IS
					+ ". to_utf8 rewrites the file on disk; to do that, pass from (latin1, windows-1252, ...)");
			}
			if(!refusals.empty()) fail(text::join("; ", refusals) + "; nothing was converted");
		}

		convertedFile converted(const std::string& path, const encodingFacts& facts) const {
			convertedFile file{path, facts.bytes(), {}, ""};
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

	void report(const orderedMap<std::string, checkedFile>& checked) {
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
		ftReport::verdict(verdict);
		for(const auto& [path, file] : checked) {
			const std::string shown = shownPath::of(path);
			ftReport::row(shown + ": " + file.described + "\n", shown + "\t" + file.record + "\n");
			ftReport::file(path);
		}
	}

	int convert(const encodingConversion& conversion, const Strings& paths, treeWalk& walk,
			const caseMisses& globCaseMisses) {
		orderedMap<std::string, encodingFacts> factsByPath;
		// The file a link leads to is converted, and the link stays.
		eachFile(paths, walk, [&factsByPath](const std::string& path, encodingFacts facts) {
			factsByPath[linkChain::followed(path)] = std::move(facts);
		});
		const int exit = conversion.applyTo(factsByPath);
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
		"for its files, less .git, node_modules and vendor; binary files and symlinks are skipped.\n"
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
	const encodingConversion conversion(parsed.flags);
	if(conversion.isAsked()) return convert(conversion, paths, walk, globCaseMisses);
	orderedMap<std::string, checkedFile> checked;
	eachFile(paths, walk, [&checked](const std::string& path, const encodingFacts& facts) {
		checked[path] = {facts.described(), facts.record(), facts.problems(), facts.isBinary()};
	});
	report(checked);
	globCaseMisses.writeNote(pathGlob::caseSelector(globCaseMisses));
	walk.notes(UNSEEN_HINT);
	return FT_OK;
}
