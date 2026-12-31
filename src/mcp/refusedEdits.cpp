#include "batchTool.h"
#include "callAdvisor.h"
#include "files.h"
#include "givenValue.h"
#include "pastedJson.h"
#include "wording.h"

#include <algorithm>
#include <utility>

namespace {
	constexpr std::size_t MOST_NAMED = 6;
	constexpr std::size_t LINE_CLIP = 60;
	constexpr double LEAST_SIMILAR_PERCENT = 60;
	// A long anchor is compared by a part this long from its start, its middle and its end, as the time a comparison
	// takes grows with the square of the length and more.
	constexpr std::size_t PART_BYTES = 300;

	struct earlierEdit {
		Json edit;
		// Whether its anchor stood in the file when the batch was refused.
		bool hadPlace;
	};

	// One path for a file, however a call named it.
	std::string realPath(const Json& file) {
		return files::resolved(file.text()).value_or(file.text());
	}

	// The edits of a call by their file's real path.
	std::unordered_map<std::string, Json::List> editsByFile(const Json& arguments) {
		std::unordered_map<std::string, Json::List> edits;
		for(const Json& edit : batchTool::editsIn(arguments)) edits[realPath(edit["file"])].push_back(edit);
		return edits;
	}

	// Its text with the line breaks that anchors have. Nothing for a pipe or a device, which may never come to an end.
	std::optional<std::string> contentOf(const std::string& file) {
		if(!files::isFile(file)) return std::nullopt;
		const std::optional<std::string> read = files::read(file);
		if(!read) return std::nullopt;
		return text::replace("\r\n", "\n", *read);
	}

	// Whether one anchor lies in the other: the second edit is then the first, sent again with its anchor put right.
	bool isSamePlace(const Json& first, const Json& second) {
		const std::string one = first["anchor"].text();
		const std::string other = second["anchor"].text();
		return text::contains(one, other) || text::contains(other, one);
	}

	bool isAmong(const Json::List& edits, const Json& edit) {
		return std::ranges::any_of(edits, [&](const Json& each) { return isSamePlace(each, edit); });
	}

	std::string withoutBackslashes(const Json& anchor) {
		return text::replace("\\", "", anchor.text());
	}

	std::string sampleOf(const std::string& anchor) {
		if(anchor.size() <= 3 * PART_BYTES) return anchor;
		return anchor.substr(0, PART_BYTES) + anchor.substr((anchor.size() - PART_BYTES) / 2, PART_BYTES)
			+ anchor.substr(anchor.size() - PART_BYTES);
	}

	bool areMuchTheSame(const std::string& one, const std::string& other) {
		// The most that two texts of such lengths can have in common.
		const double mostPercent = 200.0 * static_cast<double>(std::min(one.size(), other.size()))
			/ static_cast<double>(std::max<std::size_t>(1, one.size() + other.size()));
		if(mostPercent < LEAST_SIMILAR_PERCENT) return false;
		return text::similarPercent(sampleOf(one), sampleOf(other)) >= LEAST_SIMILAR_PERCENT;
	}

	// Whether some edit is another one put right: it writes the same text, or its anchor is much the same.
	bool isPutRightIn(const Json::List& edits, const Json& edit) {
		const std::string anchor = withoutBackslashes(edit["anchor"]);
		return std::ranges::any_of(edits, [&](const Json& each) {
			if(!each["with"].text().empty() && each["with"] == edit["with"]) return true;
			return areMuchTheSame(withoutBackslashes(each["anchor"]), anchor);
		});
	}

	// Whether the file shows the edit was never made: its replacement stands nowhere, and its anchor in one place. An
	// anchor that is gone was taken out by another call. An edit by a pattern, or by an anchor the file never had, is
	// missing unless one like it was sent since.
	bool isMissingFrom(const std::string& content, const earlierEdit& earlier, const Json::List& sent) {
		const Json& edit = earlier.edit;
		if(!edit["with"].text().empty() && text::contains(content, edit["with"].text())) return false;
		const long long places = text::countOf(content, edit["anchor"].text());
		if(places == 0 && earlier.hadPlace) return false;
		if(edit["regex"].truthy() || places == 0) return !isPutRightIn(sent, edit);
		return places == 1;
	}

	std::string firstLine(const Json& edit) {
		const std::string anchor = text::trim(edit["anchor"].text());
		if(edit["regex"].truthy()) return "regex /" + utf8Text::clipped(anchor, LINE_CLIP) + "/";
		return "'" + utf8Text::clipped(anchor.substr(0, anchor.find('\n')), LINE_CLIP) + "'";
	}

	std::string noteOn(const std::string& file, const Json::List& missing) {
		Strings named;
		for(const Json& edit : missing) {
			if(named.size() < MOST_NAMED) named.push_back(firstLine(edit));
		}
		std::string places = text::join(", ", named);
		if(missing.size() > named.size()) places += " and " + std::to_string(missing.size() - named.size()) + " more";
		return file + " is not finished: the batch ft refused wrote NOTHING, and this call left out "
			+ quantity::of(missing.size(), "edit", "edits")
			+ " of it that the file still lacks, at " + places + "; send what the task still needs";
	}

	// Where a move or a copy to this place put its files: there, or under their own names in a folder.
	Strings targetsOf(const Json& from, const Json& to, const Json& arguments) {
		const Strings targets = calledWith::resolved({to}, arguments);
		if(targets.empty() || !files::isFolder(targets[0])) return targets;
		Strings inside;
		for(const std::string& path : givenValue::texts(from)) inside.push_back(targets[0] + "/" + files::nameOf(path));
		return inside;
	}

	// The files that a call gave another content whole. An edit refused on one of them was of a text that is gone.
	Strings filesReplaced(const calledWith::call& call) {
		const Json& given = call.arguments;
		if(call.tool == "ft_write") return calledWith::resolved({given["file"]}, given);
		if(call.tool != "ft_mv" && call.tool != "ft_cp") return {};
		Strings files = targetsOf(given["from"], given["to"], given);
		const Json moves = pastedJson::orDecoded(given["moves"]);
		for(const Json& move : moves.items()) {
			givenValue::append(files, targetsOf(move["from"], move["to"], given));
		}
		return files;
	}

	// A refused batch writes none of its edits, and a model that sends again only the one whose anchor missed takes the
	// others for made: the reply says "success". So the edits of a refused batch are kept until a batch writes the
	// file, and the reply to that call names those it left out. They are dropped before that when the file is written
	// whole, has another put in its place, or goes. Measured: Haiku lost three edits of four so. A batch refused in part
	// does the same for the files it wrote.
	class refusedEdits : public callAdvisor {
	public:
		bool leads() const override { return true; }

		Strings notesFor(const std::string& tool, const Json& arguments) override {
			if(notesOnPart) return std::exchange(notesOnPart, std::nullopt).value();
			Strings notes;
			if(!isWritingBatch(tool, arguments)) return notes;
			for(const auto& [file, sent] : editsByFile(arguments)) {
				const Json::List missing = leftOut(file, sent);
				if(!missing.empty()) notes.push_back(noteOn(file, missing));
			}
			return notes;
		}

		void remember(const std::string& tool, const Json& arguments) override {
			if(refused.empty()) return;
			for(const calledWith::call& call : calledWith::calls(tool, arguments)) {
				for(const std::string& file : filesReplaced(call)) refused.erase(realPath(file));
			}
			std::erase_if(refused, [](const auto& entry) { return !files::exists(entry.first); });
			if(!isWritingBatch(tool, arguments)) return;
			for(const auto& [file, sent] : editsByFile(arguments)) refused.erase(file);
		}

		void rememberRefusal(const std::string& tool, const Json& arguments, const std::string& answer) override {
			notesOnPart.reset();
			if(!isWritingBatch(tool, arguments)) return;
			const Json report = Json::parse(answer).value;
			if(report["failed"].size() == 0) return;
			std::unordered_map<std::string, Json::List> given = editsByFile(arguments);
			for(const Json& failed : report["failed"].items()) {
				const std::string file = realPath(failed["file"]);
				// No batch can edit what is there and no regular file, so none can leave out an edit of it.
				if(files::exists(file) && !files::isFile(file)) {
					refused.erase(file);
					continue;
				}
				keep(refused[file], given[file], contentOf(file).value_or(""));
			}
			if(hasChangedAFile(report)) notesOnPart = notesOnWritten(report, given);
		}

	private:
		// The edits of each file's refused batches, by the file's real path.
		std::unordered_map<std::string, std::vector<earlierEdit>> refused;
		// The notes on the files that a batch refused in part did write, from its remembrance until the dispatcher asks for
		// them, which it does at once.
		std::optional<Strings> notesOnPart;

		// Whether a batch that refused some file is refused in part: one that changed none is refused whole.
		static bool hasChangedAFile(const Json& report) {
			const Json::List& written = report["written"].items();
			return std::ranges::any_of(written, [](const Json& file) { return file["changed"].truthy(); });
		}

		// The notes on the files a report lists as written, whose earlier edits are dropped with that.
		Strings notesOnWritten(const Json& report, const std::unordered_map<std::string, Json::List>& given) {
			Strings notes;
			for(const Json& written : report["written"].items()) {
				const std::string file = realPath(written["file"]);
				const auto sent = given.find(file);
				if(sent == given.end()) continue;
				const Json::List missing = leftOut(file, sent->second);
				if(!missing.empty()) notes.push_back(noteOn(file, missing));
				refused.erase(file);
			}
			return notes;
		}

		static bool isWritingBatch(const std::string& tool, const Json& arguments) {
			return tool == "ft_batch" && !arguments["dry"].truthy();
		}

		// An edit sent again takes the place of its earlier form.
		static void keep(std::vector<earlierEdit>& kept, const Json::List& given, const std::string& content) {
			std::erase_if(kept, [&](const earlierEdit& earlier) { return isAmong(given, earlier.edit); });
			for(const Json& edit : given) kept.push_back({edit, text::contains(content, edit["anchor"].text())});
		}

		Json::List leftOut(const std::string& file, const Json::List& sent) const {
			Json::List missing;
			const auto earlier = refused.find(file);
			if(earlier == refused.end()) return missing;
			const std::optional<std::string> content = contentOf(file);
			if(!content) return missing;
			for(const earlierEdit& each : earlier->second) {
				if(!isAmong(sent, each.edit) && isMissingFrom(*content, each, sent)) missing.push_back(each.edit);
			}
			return missing;
		}
	};
}

callAdvisors::Made callAdvisors::refusedEdits() {
	return std::make_unique<::refusedEdits>();
}
