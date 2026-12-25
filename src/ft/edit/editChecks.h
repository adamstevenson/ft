#pragma once
#include "batchSegments.h"
#include "editPlace.h"
#include "fileHabit.h"
#include "textEdit.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

// What the edits of a batch may have got wrong and the caller is to check: text beside an anchor written twice,
// indentation lost, a habit of the file broken. Each is kept with its place in the text, which later edits move.
class editChecks {
public:
	// Of edits to this file, which must outlive them.
	explicit editChecks(const std::string& original) : original(original) {}

	// Looks at the edits one command makes of this content, in the order of their places, before they are made.
	void add(const batchSegment& segment, std::size_t number, const std::string& content,
		const std::vector<textEdit>& edits);
	// "L12-15 edit #2: it leaves two blank lines in a row after ..." for each, with its lines in the finished text.
	Strings wordsFor(const std::string& updated) const;

	// The habits of the file that a text written into it breaks.
	static std::vector<habitBreak> habitsBroken(const std::string& written, const std::string& original);

private:
	// The words for what an edit of a content got wrong, '' for nothing.
	using slipTest = std::function<std::string(const std::string& content, const textEdit& edit)>;

	struct check {
		std::size_t number;
		// Those of a broken habit are put together last, from the finished line.
		std::string words;
		editPlace place;
		std::optional<habitBreak> habit = std::nullopt;
		// For a slip: how to look for it again, and the text its edit replaced.
		slipTest test = nullptr;
		std::string removed = "";
		// Between the edit's number and the words.
		std::string joint = ": ";
		// Whether later edits changed what stands at the place or beside it, or wrote over an end of it.
		bool isTouched = false;
		bool isLost = false;

		void follow(const std::vector<textEdit>& edits);
		// '' once a later edit of the batch has put it right.
		std::string wordsIn(const std::string& updated) const;
	};

	const std::string& original;
	std::vector<check> checks;
	std::size_t unlisted = 0;
	bool hasMove = false;

	void keep(check found);
	// Looks for a slip in an edit whose replacement is to be at the place.
	void lookForSlip(std::size_t number, const std::string& content, const textEdit& edit, const editPlace& place,
		const slipTest& test);
	void lookAtDeletions(std::size_t number, const std::string& content, const std::vector<textEdit>& edits,
		const std::vector<editPlace>& places);
	void lookAtReplacements(std::size_t number, const std::string& content, const std::vector<textEdit>& edits,
		const std::vector<editPlace>& places);
	void lookForMove(std::size_t number, const std::string& content, const textEdit& edit);
	void lookForEmptiedLines(std::size_t number, const std::string& content, const std::vector<textEdit>& edits);
};
