// ft batch edits that name their place by line numbers, by a pattern, or by an anchor with a line hint.
#include "answerWords.h"
#include "batchPayload.h"
#include "testCase.h"

namespace {
	using namespace answerWords;
	using namespace batchPayload;

	// The numbers are those of the file as it was, in whatever order the edits come.
	void lineNumbers(testCase& test) {
		const std::string five = "L1\nL2\nL3\nL4\nL5\n";
		checkEdit(test, "line numbers auto-adjust for an earlier delete", {.file = "shift.txt", .before = five,
			.payload = section("delete L2") + section("replace L4") + section("with", "DDD"), .after = "L1\nL3\nDDD\nL5\n"});
		checkEdit(test, "line-addressed edits are order-independent given bottom-up", {.file = "order.txt", .before = five,
			.payload = section("delete L4") + section("replace L2") + section("with", "YYY"), .after = "L1\nYYY\nL3\nL5\n"});
		checkEdit(test, "line addresses are order-free across replace/delete", {.file = "scramble.txt",
			.before = five + "L6\n",
			.payload = section("delete L5") + section("replace L2") + section("with", "B2") + section("delete L3"),
			.after = "L1\nB2\nL4\nL6\n"});
		checkEdit(test, "an anchor edit above a later line address shifts it", {.file = "mix.txt",
			.before = "alpha\nL2\nL3\nL4\n",
			.payload = replacing("alpha", "alpha\nADDED") + section("replace L3") + section("with", "X"),
			.after = "alpha\nADDED\nL2\nX\nL4\n"});
		checkEdit(test, "batch delete L range removes the lines", {.file = "lr.txt", .before = "a\nb\nc\nd\ne\n",
			.payload = section("delete L2-3") + END, .after = "a\nd\ne\n"});
		checkEdit(test, "batch replace L range swaps the lines", {.file = "rr.txt", .before = "a\nb\nc\nd\n",
			.payload = section("replace L2-3") + section("with", "BC") + END, .after = "a\nBC\nd\n"});
	}

	// There is no anchor to tell the new lines from, so "with" may be left out.
	void linesWithoutWith(testCase& test) {
		checkEdit(test, "line-addressed replace still works with an explicit with", {.file = "la1.txt",
			.before = "one\ntwo\nthree\n", .payload = section("replace L2") + section("with", "TWO") + END,
			.after = "one\nTWO\nthree\n"});
		checkEdit(test, "line-addressed replace may OMIT with (implicit body, multiple edits)", {.file = "la2.txt",
			.before = "one\ntwo\nthree\nfour\n", .payload = section("replace L2", "TWO") + section("replace L4", "FOUR") + END,
			.after = "one\nTWO\nthree\nFOUR\n"});
		checkEdit(test, "line-RANGE replace without with expands to the given lines", {.file = "la3.txt",
			.before = "a\nb\nc\nd\n", .payload = section("replace L2-3", "B\nC\nEXTRA") + END, .after = "a\nB\nC\nEXTRA\nd\n"});
		checkEdit(test, "delete L<range> takes no with (line-addressed)", {.file = "cd1.txt", .before = "a\nb\nc\nd\n",
			.payload = section("delete L2-3") + END, .after = "a\nd\n"});
		checkEdit(test, "replace L with a file filter honours implicit with", {.file = "cf1.php", .before = "1\n2\n3\n",
			.payload = section("replace L2 in cf1.php", "TWO") + END, .after = "1\nTWO\n3\n"});
	}

	void patterns(testCase& test) {
		checkEdit(test, "batch delete by regex removes the matching line", {.file = "dre.txt",
			.before = "keep\ndrop me\nkeep\n", .payload = section("delete re", "^drop") + END, .after = "keep\nkeep\n"});
		checkEdit(test, "batch delete re all removes every match", {.file = "dra.txt", .before = "x\ndrop\ny\ndrop\n",
			.payload = section("delete re all", "^drop$") + END, .after = "x\ny\n"});
		checkEdit(test, "batch replace by regex swaps the matching line", {.file = "rre.txt", .before = "one\ntwo\nthree\n",
			.payload = section("replace re", "^two$") + section("with", "TWO") + END, .after = "one\nTWO\nthree\n"});
		const programAnswer none = test.ft({"batch", "rre.txt"}, {.input = section("delete re", "zzznope") + END});
		test.check("batch regex with no match refuses", none.exit != 0, none.all());
		const programAnswer many = test.ft({"batch", "rre.txt"}, {.input = section("delete re", ".") + END});
		test.check("batch regex matching many lines refuses without all", many.exit != 0 && hasInAnyCase(many.errors, "all"),
			many.all());
	}

	void hints(testCase& test) {
		checkEdit(test, "a line hint picks the intended site of an ambiguous anchor", {.file = "hint.txt",
			.before = "a\nx = 1;\nb\nc\nd\ne\nf\ng\nx = 1;\nz\n", .payload = replacing("@9", "x = 1;", "x = 2;") + END,
			.after = "a\nx = 1;\nb\nc\nd\ne\nf\ng\nx = 2;\nz\n"});
		checkEdit(test, "of two matches within the window the one on the hinted line is taken", {.file = "hint3.txt",
			.before = "a\nb\nc\nd\nq\nq\nz\n", .payload = replacing("@5", "q", "Q") + END, .after = "a\nb\nc\nd\nQ\nq\nz\n"});
		checkEdit(test, "a hint steers replace to the right duplicate", {.file = "hint6.txt",
			.before = "mark\nb\nc\nd\ne\nf\ng\nh\nmark\nz\n", .payload = replacing("@9", "mark", "MARKED") + END,
			.after = "mark\nb\nc\nd\ne\nf\ng\nh\nMARKED\nz\n"});
		// The text of the anchor counts for more than a stale number.
		test.write("hint4.txt", "only = 1;\nb\nc\nd\ne\nf\ng\nh\ni\nj\nk\nl\nm\n");
		const programAnswer outside = test.ft({"batch", "hint4.txt"},
			{.input = replacing("@12", "only = 1;", "only = 2;") + END});
		test.check("a unique match outside the window applies with a notice", outside.exit == 0 && outside.says("outside")
			&& text::contains(test.read("hint4.txt"), "only = 2;"), outside.all());
	}

	void refusedHints(testCase& test) {
		checkRefusal(test, "many matches but none near the hint refuses", {.file = "hint5.txt",
			.content = "q\nb\nc\nd\ne\nf\ng\nh\nq\n", .payload = replacing("@5", "q", "Q") + END, .words = "none within"});
		// How near is near enough is the tool's business.
		checkRefusal(test, "a slop suffix is refused - one hint syntax only", {.file = "hint2.txt",
			.content = "a\nb\nc\nd\ne\nf\ng\nh\ntarget\nz\n", .payload = replacing("@9~2", "target", "TARGET") + END, .exit = 1,
			.words = "@<line>"});
		checkRefusal(test, "a malformed line hint is refused", {.file = "hint6.txt", .content = "mark\nq\n",
			.payload = replacing("@x3", "q", "Q") + END, .exit = 1, .words = "line hint"});
	}

	const testGroup GROUP("unit", {{"batch by line numbers", lineNumbers},
		{"batch by line numbers without with", linesWithoutWith}, {"batch by a pattern", patterns},
		{"batch with line hints", hints}, {"batch with refused hints", refusedHints}});
}
