#include "argParser.h"
#include "commands.h"
#include "declarationScan.h"
#include "decodedFile.h"
#include "fail.h"
#include "fileFormats.h"
#include "files.h"
#include "ftReport.h"
#include "shownPath.h"
#include "skippedFolders.h"
#include "toolMentions.h"
#include "treeWalk.h"
#include "unreadableFolder.h"
#include "wording.h"

#include <algorithm>
#include <optional>

namespace {
	class indexCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};

	Strings codeExtensions() {
		Strings extensions;
		for(const auto& format : fileFormats::all()) {
			if(!format->isProgram()) continue;
			for(const std::string& extension : format->extensions()) extensions.push_back(extension);
		}
		return extensions;
	}

	struct codeFiles {
		// In the order of their paths, less symlinks, which could point outside the tree.
		Strings paths;
		Strings unreadableFolders;

		static codeFiles in(const std::string& folder) {
			codeFiles found;
			treeWalk walk(skippedFolders::NOT_OWN_CODE);
			walk.entries(folder, [&](const walkedEntry& entry) {
				if(entry.isFile() && fileFormats::of(entry.path()).isProgram()) found.paths.push_back(entry.path());
			});
			std::sort(found.paths.begin(), found.paths.end());
			found.unreadableFolders = walk.unreadable();
			return found;
		}
	};

	// "could not read a.php, keys/ (mode 0000: not entered, not listed)", '' when all was read.
	std::string unreadWords(const Strings& files, const Strings& folders) {
		Strings unread;
		if(!files.empty()) unread.push_back(briefList::ofPaths(files));
		if(!folders.empty()) unread.push_back(unreadableFolder::listed(folders));
		if(unread.empty()) return "";
		return "could not read " + text::join(", ", unread);
	}

	// Prints one file's declarations and answers how many, nothing for a file that cannot be read. The path is relative
	// to the folder indexed, so the index reads the same wherever the tree lives.
	std::optional<std::size_t> indexFile(const std::string& folder, const std::string& path) {
		std::unique_ptr<byteStream> stream;
		if(failureOf([&]() { stream = decodedFile::open(path); })) return std::nullopt;
		const declarationScan scan = declarationScan::of(*stream, fileFormats::of(path));
		const std::string relative = files::below(folder, path);
		for(const auto& [number, declaration] : scan.declarations()) {
			const std::string place = relative + ":" + std::to_string(number);
			const std::string trimmed = utf8Text::clipped(text::trim(declaration), declarationScan::SHOWN_WIDTH);
			ftReport::row(place + ": " + trimmed + "\n", place + "\t" + trimmed + "\n");
		}
		if(!scan.declarations().empty()) ftReport::file(path);
		return scan.declarations().size();
	}
}

commands::Made commands::index() {
	return std::make_unique<indexCommand>();
}

std::string indexCommand::name() const {
	return "index";
}

std::string indexCommand::summary() const {
	return "list every declaration across a directory tree (a cross-file index)";
}

std::string indexCommand::helpText() const {
	return "usage: ft index <dir>\n\n"
		"Walks the directory for code files and prints every declaration\n"
		"(classes, functions, methods, consts) as 'path:line: declaration', so the\n"
		"whole tree becomes one greppable index — where ft outline maps a single\n"
		"file, ft index spans them all.\n\n"
		+ text::wrap("Indexes " + text::join(", ", codeExtensions()) + " files; skips "
			+ text::join(", ", skippedFolders::NOT_OWN_CODE)
			+ " and symlinks. Files and folders that cannot be read are named.", 72) + "\n"
		"An extensionless file is indexed too when its #! line names the program of\none of these.\n";
}

Json indexCommand::spec() const {
	return Json::object({
		{"tool", "index"},
		{"input", nullptr},
		{"data", "path:line, declaration"},
		{"examples", Json::list({
			Json::object({{"args", Json::list({"{dir}"})}, {"expect", "result"}}),
			Json::object({{"args", Json::list({"{dir}/sub"})}, {"expect", "noResult"}}),
		})},
		{"description", "Every declaration (class, function, method, const) under a folder as \"path:line: declaration\", "
			"to find a symbol"
			" you cannot place" + toolMentions::advice("; ft_outline maps one file")
			+ ". Code files and #! scripts; skips .git, vendor, node_modules."},
		{"params", Json::object({
			{"dir", Json::object({{"type", "string"}, {"cli", "positional"}, {"path", true}, {"required", true}, {"terse", true},
				{"description", "Folder to index"}})},
		})},
		{"records", true},
	});
}

int indexCommand::run(const Strings& arguments) {
	const Strings positional = argParser::parseSpec(spec(), arguments).positional;
	if(positional.size() != 1) fail("usage: ft index <dir>");
	std::string folder = positional[0];
	if(folder != "/") folder = text::trimRight(folder, "/");
	if(!files::isFolder(folder)) fail("not a directory: " + folder);
	const codeFiles found = codeFiles::in(folder);
	ftReport::hold();
	std::size_t total = 0;
	Strings unread;
	for(const std::string& path : found.paths) {
		const std::optional<std::size_t> count = indexFile(folder, path);
		if(!count) unread.push_back(path);
		total += count.value_or(0);
	}
	const std::string searched = quantity::of(found.paths.size() - unread.size(), "code file",
		"code files") + " under " + shownPath::of(folder);
	std::string missing = unreadWords(unread, found.unreadableFolders);
	if(total == 0) {
		if(!missing.empty()) missing.insert(0, "; ");
		return ftReport::noResult("no declarations in " + searched + missing);
	}
	ftReport::verdict(quantity::of(total, "declaration", "declarations") + " in " + searched);
	if(!missing.empty()) ftReport::note(missing);
	return FT_OK;
}
