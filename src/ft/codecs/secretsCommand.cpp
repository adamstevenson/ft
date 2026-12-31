#include "absentPaths.h"
#include "archiveKind.h"
#include "argParser.h"
#include "commands.h"
#include "decodedFile.h"
#include "descent.h"
#include "encoding.h"
#include "encodingFacts.h"
#include "fail.h"
#include "files.h"
#include "fileTree.h"
#include "ftReport.h"
#include "ftSchema.h"
#include "givenFiles.h"
#include "givenPath.h"
#include "nameGlobs.h"
#include "pathGlob.h"
#include "pathKind.h"
#include "secretRules.h"
#include "shownPath.h"
#include "wording.h"

#include <algorithm>
#include <functional>
#include <set>

namespace {
	constexpr const char* USAGE = "usage: ft secrets [--allow <globs>] <path...>";
	constexpr long long SIZE_LIMIT = 16777216;
	constexpr std::size_t SHOWN = 100;

	// Padded by its characters, not its bytes: the ellipsis of a masked value is one character in three bytes.
	std::string padded(const std::string& masked, std::size_t width) {
		return text::padRight(masked, width + masked.size() - encoding::length(masked));
	}

	// One ft secrets run: walks the paths, reads archives' members, and keeps every finding.
	class secretScan {
	public:
		explicit secretScan(const Strings& allowed) : allowed(allowed) {}

		// A path given by name has to be readable, where one met in a folder is only named when it is not. Reading a pipe
		// or a device might never end.
		void scan(const std::string& path) {
			if(!fileTree::occupied(path)) fail(absentPaths::words({path}));
			const std::string place = files::resolved(path).value_or(path);
			if(files::isFolder(path)) {
				scanFolder(path, text::trimRight(place, "/"));
				return;
			}
			if(isAllowed(files::nameOf(path), path)) return;
			const std::optional<struct stat> status = files::status(path);
			if(status && !pathKind::isFile(*status)) {
				fail(shownPath::of(path) + " is " + pathKind::phrase(*status) + ", and a file or folder is needed");
			}
			if(places.insert(place).second) scanFile(path);
		}

		// One that a glob matched is treated as one met in a folder: a pipe or a device is passed over.
		void scanMatched(const std::string& path) {
			const std::optional<struct stat> status = files::status(path);
			if(status && !pathKind::isFile(*status) && !pathKind::isFolder(*status)) return;
			lookInto(path, [&]() { scan(path); });
		}

		// The case misses are the files a glob given passed over by case, named after the verdict.
		int report(const caseMisses& globCaseMisses) {
			const std::string caseSelector = pathGlob::caseSelector(globCaseMisses);
			if(findings.empty()) return ftReport::noResult(verdict() + globCaseMisses.clause(caseSelector));
			ftReport::verdict(verdict());
			globCaseMisses.writeNote(caseSelector);
			const std::size_t total = findings.size();
			if(total > SHOWN) std::stable_partition(findings.begin(), findings.end(), isLikely);
			for(std::size_t index = 0; index < total; index++) {
				const auto& [source, line, secret, file] = findings[index];
				const std::string location = source + ":" + std::to_string(line);
				std::string confidence = "possible";
				if(secret.isLikely) confidence = "likely";
				std::string shown;
				if(index < SHOWN) {
					shown = text::padRight(location, 30) + " " + text::padRight(secret.kind, 20) + " " + padded(secret.shown, 24)
						+ " " + confidence + "\n";
				}
				ftReport::row(shown, location + "\t" + secret.kind + "\t" + secret.shown + "\t" + confidence + "\n");
				if(!file.empty()) ftReport::file(file);
			}
			if(total > SHOWN) {
				const long long likely = std::count_if(findings.begin() + SHOWN, findings.end(), isLikely);
				ftReport::note(quantity::of(total - SHOWN, "more finding", "more findings") + " (" + std::to_string(likely)
					+ " likely); scan fewer paths to see all");
			}
			return FT_OK;
		}

	private:
		struct locatedFinding {
			// The file as shown, "archive!member" for a member of an archive.
			std::string source;
			long long line;
			secretRules::finding secret;
			// The file on disk, '' for an archive's member.
			std::string file;
		};

		Strings allowed;
		// The files scanned, by their paths without links: two of the paths given may lead to one file.
		std::set<std::string> places;
		std::vector<locatedFinding> findings;
		long long scanned = 0;
		long long binary = 0;
		// The files over SIZE_LIMIT, as shown.
		Strings large;
		// The lines PCRE gave up on, "file:line".
		Strings unchecked;
		// What was not read whole in the folders, each with the reason.
		Strings unread;

		static bool isLikely(const locatedFinding& found) {
			return found.secret.isLikely;
		}

		std::string verdict() const {
			return foundWords() + unreadWords() + ".";
		}

		std::string foundWords() const {
			if(findings.empty()) return "no secrets found in " + quantity::of(scanned, "file", "files");
			const long long likely = std::count_if(findings.begin(), findings.end(), isLikely);
			const long long possible = static_cast<long long>(findings.size()) - likely;
			std::set<std::string> sources;
			for(const locatedFinding& found : findings) sources.insert(found.source);
			const std::string where = " in " + quantity::of(sources.size(), "file", "files");
			const std::string likelyWords = quantity::of(likely, "likely secret", "likely secrets");
			if(likely == 0) {
				return quantity::of(possible, "possible secret", "possible secrets") + where
					+ "; check them before sharing";
			}
			if(possible == 0) return likelyWords + where + "; do not share them";
			return likelyWords + " and " + quantity::of(possible, "possible one", "possible ones") + where
				+ "; do not share them";
		}

		// What a secret may still be in, '' when all was read.
		std::string unreadWords() const {
			std::string words;
			Strings skipped;
			if(binary > 0) skipped.push_back(quantity::of(binary, "binary file", "binary files") + " skipped");
			if(!large.empty()) {
				skipped.push_back(quantity::of(large.size(), "file", "files") + " over 16MB skipped: " + briefList::of(large));
			}
			if(!skipped.empty()) words += " (" + text::join(", ", skipped) + ")";
			if(!unchecked.empty()) {
				words += "; " + quantity::of(unchecked.size(), "line is", "lines are")
					+ " too long to be checked whole: " + briefList::of(unchecked);
			}
			if(!unread.empty()) words += "; could not be read whole: " + briefList::of(unread);
			return words;
		}

		// One file that cannot be read hides nothing that the others hold.
		void lookInto(const std::string& path, const std::function<void()>& work) {
			const std::optional<ftError> failure = failureOf(work);
			if(!failure) return;
			std::string reason = failure->message;
			if(!text::contains(reason, shownPath::of(path))) reason = shownPath::of(path) + " (" + reason + ")";
			unread.push_back(shownPath::onOneLine(reason));
		}

		void scanFolder(const std::string& root, const std::string& place) {
			descent<std::string, std::string> way;
			way.enter(root, fileTree::entries(root));
			while(way.next()) {
				const std::string path = way.folder() + "/" + way.entry();
				if(way.entry() == ".git" || files::isLink(path) || isAllowed(path.substr(root.size() + 1), path)) continue;
				if(files::isFolder(path)) {
					lookInto(path, [&]() { way.enter(path, fileTree::entries(path)); });
				} else if(files::isFile(path) && places.insert(place + path.substr(root.size())).second) {
					lookInto(path, [&]() { scanFile(path); });
				}
			}
		}

		// An allow glob matches the path under the folder scanned, the path as shown, or the name.
		bool isAllowed(const std::string& relative, const std::string& path) const {
			if(allowed.empty()) return false;
			return nameGlobs::anyMatch(relative, allowed) || nameGlobs::anyMatch(shownPath::whole(path), allowed)
				|| nameGlobs::anyMatch(files::nameOf(path), allowed);
		}

		// A file only named like a compressed one, as a Breton translation in fr.br is, is read as it is.
		static bool isArchive(const std::string& path) {
			const std::string kind = archiveKind::recognised(path);
			if(kind == archiveKind::COMPRESSED_FILE) return !decodedFile::compressionOf(path).empty();
			return !kind.empty();
		}

		void scanFile(const std::string& path) {
			if(isArchive(path)) {
				scanArchive(path);
				return;
			}
			if(files::size(path) > SIZE_LIMIT) {
				large.push_back(shownPath::of(path));
				return;
			}
			std::optional<std::string> content = files::read(path);
			if(!content) fail("cannot read " + shownPath::of(path) + ": " + files::lastProblem());
			scanContent(std::move(*content), shownPath::of(path), files::nameOf(path), path);
		}

		void scanArchive(const std::string& path) {
			const std::string shown = shownPath::of(path);
			archiveKind::reader(path)->eachFile([&](const archiveEntry& entry, byteStream& content) {
				if(isAllowed(entry.name, entry.name)) return;
				const std::string member = shownPath::onOneLine(shown + "!" + entry.name);
				if(entry.size > SIZE_LIMIT) {
					large.push_back(member);
					return;
				}
				scanContent(content.read(SIZE_LIMIT), member, files::nameOf(entry.name), "");
			});
		}

		void scanContent(std::string content, const std::string& source, const std::string& name, const std::string& file) {
			const std::string text = encodingFacts::readableText(std::move(content));
			if(decodedFile::looksBinary(text)) {
				binary++;
				return;
			}
			scanned++;
			scanText(text, source, name, file);
		}

		void scanText(std::string_view content, const std::string& source, const std::string& name, const std::string& file) {
			for(const secretRules::finding& found : secretRules::fileFindings(name, content)) {
				findings.push_back({source, 1, found, file});
			}
			std::size_t start = 0;
			long long number = 0;
			while(start != text::npos) {
				number++;
				const std::size_t end = content.find('\n', start);
				const secretRules::lineFindings found = secretRules::onLine(content.substr(start, end - start));
				for(const secretRules::finding& secret : found.secrets) findings.push_back({source, number, secret, file});
				if(!found.isWhole) unchecked.push_back(source + ":" + std::to_string(number));
				start = end;
				if(start != text::npos) start++;
			}
		}
	};

	class secretsCommand : public ftCommand {
	public:
		std::string name() const override;
		std::string summary() const override;
		std::string helpText() const override;
		Json spec() const override;
		int run(const Strings& arguments) override;
	};
}

commands::Made commands::secrets() {
	return std::make_unique<secretsCommand>();
}

std::string secretsCommand::name() const {
	return "secrets";
}

std::string secretsCommand::summary() const {
	return "scan files, folders or archives for keys, tokens and passwords, values masked";
}

std::string secretsCommand::helpText() const {
	return std::string(USAGE) + "\n\n"
		"Looks for private keys, AWS, GitHub, Slack, Stripe, OpenAI, Anthropic and Google tokens, JWTs,\n"
		"assignments to a name such as password, SECRET_KEY or token_prod whose value is not a\n"
		"placeholder or a reference, .env files and credentials files, inside .zip and .tar archives\n"
		"too. Says first how many likely and possible secrets in how many files, then file:line, the\n"
		"kind and the value masked to its first 4 characters and its length. A whole value is never\n"
		"printed. Skips .git, symlinks and binary files. --allow takes comma-separated globs of paths\n"
		"to leave out, such as test fixtures.\n\n"
		+ argParser::optionsHelp(spec());
}

Json secretsCommand::spec() const {
	return Json::object({
		{"tool", "secrets"},
		{"input", "files"},
		{"data", "location, kind, masked value, confidence"},
		{"examples", Json::list({
			Json::object({{"args", Json::list({"{dir}/settings.env"})}, {"expect", "result"}}),
			Json::object({{"args", Json::list({"{dir}/notes.txt"})}, {"expect", "noResult"}}),
		})},
		{"description", "Scan files, folders or archives for secrets (private keys, cloud and API tokens, "
			"JWTs, password= values, .env files): a count first, then file:line, kind and the value masked. "
			"Skips binaries and .git."},
		{"records", true},
		{"okExits", Json::list({FT_OK, FT_NO_MATCH})},
		{"params", Json::object({
			{"files", sharedParams::param("files", Json::object({{"cli", "positional"}, {"path", true}, {"required", true}}))},
			{"allow", Json::object({{"type", "string"}, {"cli", "--allow"}, {"placeholder", "globs"},
				{"description", "Path globs to skip (a,b)"}})},
		})},
	});
}

int secretsCommand::run(const Strings& arguments) {
	const parsedArguments parsed = argParser::parseSpec(spec(), arguments);
	caseMisses globCaseMisses;
	Strings paths;
	// The paths given by name, which fail when they cannot be read, also where a glob matches them too.
	std::set<std::string> named;
	for(const std::string& written : parsed.positional) {
		const Strings found = givenFiles::expandInto({written}, globCaseMisses);
		paths.insert(paths.end(), found.begin(), found.end());
		const std::string path = givenPath::tidy(written);
		if(found == Strings{path}) named.insert(path);
	}
	if(paths.empty()) fail(USAGE);
	secretScan scan(nameGlobs::parse(parsed.flags.text("--allow")));
	for(const std::string& path : paths) {
		if(named.contains(path)) {
			scan.scan(path);
		} else {
			scan.scanMatched(path);
		}
	}
	return scan.report(globCaseMisses);
}
