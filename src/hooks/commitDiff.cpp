#include "commitDiff.h"

#include "codeFile.h"
#include "files.h"
#include "process.h"
#include "regex.h"
#include "temporaryFile.h"

#include <algorithm>

namespace {
	// More lines than any such file has.
	const std::string WHOLE_FILE_CONTEXT = "--unified=100000";
	const std::string FUNCTION_CONTEXT = "-W";
	// A change by function that comes out larger, as in a script without any, is cut to a few lines either side.
	constexpr std::size_t FUNCTION_DIFF_LIMIT = 12000;
	const std::string FALLBACK_CONTEXT = "--unified=25";
	// The owner's settings can color a diff, hand it to another program or cut it to the folder git runs in.
	const Strings DIFF = {"diff", "--no-color", "--no-ext-diff", "--no-textconv", "--no-relative"};

	// Nothing when git failed.
	std::optional<std::string> git(const std::string& folder, const Strings& arguments) {
		Strings command = {"git"};
		command.insert(command.end(), arguments.begin(), arguments.end());
		const process::result ran = process::run({.command = command, .folder = folder});
		if(!ran.started || ran.exit != 0) return std::nullopt;
		return ran.output;
	}

	std::optional<std::string> gitLine(const std::string& folder, const Strings& arguments) {
		const std::optional<std::string> output = git(folder, arguments);
		if(!output) return std::nullopt;
		return text::trimRight(*output, "\n");
	}

	// What the commit is compared with. Before the first one that is the empty tree, whose name depends on the hash the
	// repository uses.
	std::optional<std::string> parentIn(const std::string& folder) {
		if(git(folder, {"rev-parse", "--verify", "--quiet", "HEAD"})) return "HEAD";
		return gitLine(folder, {"hash-object", "-t", "tree", "/dev/null"});
	}

	// By extension, or by the #! line of a file that has none.
	bool isCode(const std::string& path) {
		if(codeFile(path).isCode()) return true;
		return files::extensionOf(path).empty() && !codeFile::scriptLanguage(path).empty();
	}

	// Whether a file that is gone from the disk was such a script, by its content in the parent or in the index.
	bool wasScript(const std::string& top, const std::string& parent, const std::string& name) {
		if(!files::extensionOf(name).empty() || files::isFile(top + "/" + name)) return false;
		const Strings places = {parent + ":" + name, ":" + name};
		return std::ranges::any_of(places, [&](const std::string& place) {
			const std::optional<std::string> content = git(top, {"cat-file", "blob", place});
			return content && !codeFile::languageNamedIn(*content).empty();
		});
	}

	// The diffs of single files. git is asked at the top of the repository, from where it names every file.
	class fileDiffs {
	public:
		// Without the drivers, when the temporary folder takes no file, a diff shows other lines around a change. The change
		// itself is all there, so it is reviewed as it is.
		fileDiffs(std::string top, Strings compared, const Strings& names)
			: top(std::move(top)), compared(std::move(compared)), attributes("review-gate-drivers-") {
			files::write(attributes.path(), drivers(names));
		}

		std::optional<std::string> of(const std::string& name) const {
			const std::string file = top + "/" + name;
			if(files::isFile(file) && files::size(file) <= codeReview::WHOLE_FILE_LIMIT) return diff(name, WHOLE_FILE_CONTEXT);
			const std::optional<std::string> byFunction = diff(name, FUNCTION_CONTEXT);
			if(!byFunction || byFunction->size() <= FUNCTION_DIFF_LIMIT) return byFunction;
			return diff(name, FALLBACK_CONTEXT);
		}

	private:
		std::string top;
		Strings compared;
		temporaryFile attributes;

		std::optional<std::string> diff(const std::string& name, const std::string& context) const {
			Strings arguments = {"--literal-pathspecs", "-c", "core.attributesFile=" + attributes.path()};
			arguments.insert(arguments.end(), DIFF.begin(), DIFF.end());
			arguments.push_back(context);
			arguments.insert(arguments.end(), compared.begin(), compared.end());
			arguments.insert(arguments.end(), {"--", name});
			return git(top, arguments);
		}

		// git finds the function around a change only through the driver of a language: without one, -W of a method that is
		// indented by tabs runs back to its class. It has none for js and ts.
		std::string drivers(const Strings& names) const {
			std::string lines = "*.php diff=php\n*.class diff=php\n*.css diff=css\n*.scss diff=css\n";
			for(const std::string& extension : codeFile::COMPILED) lines += "*." + extension + " diff=cpp\n";
			for(const std::string& name : names) {
				if(regex::matches("~\\s~", name) || codeFile::scriptLanguage(top + "/" + name) != "php") continue;
				lines += name + " diff=php\n";
			}
			return lines;
		}
	};
}

bool commitDiff::mayHoldCode() const {
	return std::ranges::any_of(scope.paths, [&](const std::string& path) {
		std::string file = path;
		if(!text::startsWith(path, "/")) file = folder + "/" + path;
		return !files::isFile(file) || isCode(file);
	});
}

std::optional<std::vector<codeReview::chunk>> commitDiff::chunks() const {
	const std::optional<std::string> top = gitLine(folder, {"rev-parse", "--show-toplevel"});
	const std::optional<std::string> parent = parentIn(folder);
	if(!top || !parent) return std::nullopt;
	Strings compared = {*parent};
	if(scope.isStagedOnly) compared.insert(compared.begin(), "--cached");

	Strings listing = DIFF;
	listing.insert(listing.end(), {"--name-only", "-z"});
	listing.insert(listing.end(), compared.begin(), compared.end());
	listing.push_back("--");
	listing.insert(listing.end(), scope.paths.begin(), scope.paths.end());
	const std::optional<std::string> listed = git(folder, listing);
	if(!listed) return std::nullopt;
	Strings names;
	for(const std::string& name : text::split(std::string_view("\0", 1), *listed)) {
		if(name.empty()) continue;
		if(isCode(*top + "/" + name) || wasScript(*top, *parent, name)) names.push_back(name);
	}

	const fileDiffs diffs(*top, compared, names);
	std::vector<codeReview::chunk> chunks;
	for(const std::string& name : names) {
		const std::optional<std::string> diff = diffs.of(name);
		if(!diff) return std::nullopt;
		chunks.push_back({*top + "/" + name, *diff});
	}
	return chunks;
}
