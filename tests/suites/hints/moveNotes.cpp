// An edit that carries unchanged lines to another place says so: a replace whose anchor spans two methods can type one
// of them again on the other side of its neighbour, which nobody asked for.
#include "testCase.h"

namespace {
	const std::string REMOVE_ITEM = R"PHP(	public function removeItem($sku)
	{
		unset($this->items[$sku]);
	})PHP";
	const std::string CALC_TOTAL = R"PHP(	public function calcTotal()
	{
		$total = 0;
		foreach ($this->items as $item) {
			$total += $item['price'] * $item['qty'];
		}
		return $total * (1 + TAX_RATE);
	})PHP";
	const std::string ITEM_COUNT = R"PHP(	public function itemCount()
	{
		return count($this->items);
	})PHP";
	const std::string IS_EMPTY = R"PHP(	public function isEmpty()
	{
		return count($this->items) === 0;
	})PHP";
	const std::string SUBTOTAL = R"PHP(	public function subtotal()
	{
		$total = 0;
		foreach ($this->items as $item) {
			$total += $item['price'] * $item['qty'];
		}
		return $total;
	})PHP";
	const std::string CALCULATE_TOTAL = R"PHP(	public function calculateTotal()
	{
		return $this->subtotal() * (1 + TAX_RATE);
	})PHP";

	struct replacedText {
		std::string anchor;
		std::string replacement;
	};

	std::string blocks(const Strings& methods) {
		return text::join("\n\n", methods);
	}

	// The note a batch of these replaces leaves on the class of the first four methods, '' when it leaves none.
	std::string moveNote(testCase& test, const std::vector<replacedText>& replaces) {
		const std::string marker = "@@ft-move-0123abcd@@";
		test.write("src/Cart.php", "<?php\nclass Cart\n{\n\tprivate $items = array();\n\n"
			+ blocks({REMOVE_ITEM, CALC_TOTAL, ITEM_COUNT, IS_EMPTY}) + "\n}\n");
		std::string payload;
		for(const replacedText& replace : replaces) {
			payload += marker + " replace\n" + replace.anchor + "\n" + marker + " with\n" + replace.replacement + "\n";
		}
		const programAnswer edited = test.ft({"batch", "src/Cart.php"}, {.input = payload});
		if(edited.exit != 0) return "batch failed: " + edited.all();
		for(const std::string& note : edited.notes()) {
			if(text::contains(note, " unchanged line")) return note;
		}
		return "";
	}

	void movedMethods(testCase& test) {
		// When two methods trade places, the longer one is the order kept, so the shorter one is named as moved. The first
		// edit changes nothing so that the note must name the edit that moved, #2, not the first of the batch.
		const std::string firstLine = "\tpublic function itemCount()";
		test.same("a swap of two methods names the shorter as moved above the outermost line it crossed, and its edit number",
			moveNote(test, {{firstLine, firstLine}, {blocks({CALC_TOTAL, ITEM_COUNT}), blocks({ITEM_COUNT, CALC_TOTAL})}}),
			"src/Cart.php L11-23 edit #2 moved 4 unchanged lines (public function itemCount() …) from below "
			"public function calcTotal() to above it; if the change did not ask for a move, keep them where they were");
		test.same("a replace that re-types a method below the one it stood above says so",
			moveNote(test, {{blocks({REMOVE_ITEM, CALC_TOTAL}), blocks({CALC_TOTAL, REMOVE_ITEM})}}),
			"src/Cart.php L6-18 edit #1 moved 4 unchanged lines (public function removeItem($sku) …) from above "
			"public function calcTotal() to below it; if the change did not ask for a move, keep them where they were");
	}

	// A rename with a new method beside it keeps every old line in order, wherever the task wanted the new one.
	void newMethods(testCase& test) {
		const std::string lastLine = "\tpublic function isEmpty()";
		test.same("a rename with a new method added before it is no move",
			moveNote(test, {{CALC_TOTAL, blocks({SUBTOTAL, CALCULATE_TOTAL})}}), "");
		test.same("an edit spanning four methods that renames one and adds one beside it is no move",
			moveNote(test, {{blocks({REMOVE_ITEM, CALC_TOTAL, ITEM_COUNT, lastLine}),
				blocks({REMOVE_ITEM, SUBTOTAL, CALCULATE_TOTAL, ITEM_COUNT, lastLine})}}), "");
		test.same("a rename with a new method added after it is no move",
			moveNote(test, {{CALC_TOTAL, blocks({CALCULATE_TOTAL, SUBTOTAL})}}), "");
		test.same("an edit that only adds lines is no move",
			moveNote(test, {{ITEM_COUNT, blocks({ITEM_COUNT, SUBTOTAL})}}), "");
	}

	void changesInPlace(testCase& test) {
		const std::string renamed = text::replace("calcTotal", "grandTotal", CALC_TOTAL);
		test.same("an edit that changes lines in place is no move",
			moveNote(test, {{CALC_TOTAL, text::replace("$total = 0;", "$total = 0.0;", renamed)}}), "");
		const std::string start = "\t\t$total = 0;";
		const std::string loop = "\t\tforeach ($this->items as $item) {";
		test.same("a swap of two one-line statements is under the size of a move",
			moveNote(test, {{start + "\n" + loop, loop + "\n" + start}}), "");
		test.same("a block indented anew is no move",
			moveNote(test, {{ITEM_COUNT, text::replace("\n\t", "\n\t\t", "\t" + ITEM_COUNT)}}), "");
	}

	const testGroup GROUP("hints", {{"moved methods", movedMethods}, {"new methods are no move", newMethods},
		{"changes in place are no move", changesInPlace}});
}
