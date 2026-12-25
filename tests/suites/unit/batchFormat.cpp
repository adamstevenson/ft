// The payload of ft batch: which boundaries and commands it reads, and how it refuses the others.
#include "answerWords.h"
#include "batchPayload.h"
#include "regex.h"
#include "testCase.h"

namespace {
	using namespace answerWords;
	using namespace batchPayload;

	std::string withBoundary(const std::string& boundary, const std::string& payload) {
		return text::replace(BOUNDARY, boundary, payload);
	}

	void boundaries(testCase& test) {
		checkEdit(test, "replace --stdin boundary is per call, so --ft-- in text is fine", {.file = "sep.txt",
			.before = "value: --ft--\n", .payload = replacing("--ft--", "MARKER"), .after = "value: MARKER\n"});
		checkEdit(test, "F: a blank line before the boundary is skipped", {.file = "f2.txt", .before = "one\n",
			.payload = "\n" + replacing("one", "two"), .after = "two\n"});
		test.write("f4.txt", "x\n");
		const programAnswer repeated = test.ft({"batch", "f4.txt"}, {.input = replacing("a", "b") + replacing("c", "d")});
		test.check("F: a repeated boundary is just another edit for batch", repeated.exit == 0 || repeated.exit == 2,
			repeated.all());

		// A closing boundary, as MIME has one, is no error: it can mean nothing else.
		const programAnswer closed = checkEdit(test, "a trailing closing boundary is accepted", {.file = "closed.txt",
			.before = "search\n", .payload = replacing("search", "replacement") + END, .after = "replacement\n"});
		test.same("the closing-boundary edit lands", test.read("closed.txt"), "replacement\n");
		checkEdit(test, "F: a trailing closing boundary is accepted", {.file = "f1.txt", .before = "alpha\n",
			.payload = replacing("alpha", "beta") + END, .after = "beta\n"});
		test.same("F: the closing-boundary edit lands", test.read("f1.txt"), "beta\n");
		checkRefusal(test, "content after the closing boundary is an error, not a silent drop", {.file = "rb3.txt",
			.content = "alpha\nbeta\n", .payload = replacing("alpha", "ALPHA") + END + replacing("beta", "BETA") + END,
			.exit = 1, .words = "closing boundary"});
		test.same("post-terminator content writes nothing", test.read("rb3.txt"), "alpha\nbeta\n");
	}

	void withoutBoundary(testCase& test) {
		test.write("sep.txt", "value: MARKER\n");
		const programAnswer once = test.ft({"batch", "sep.txt"}, {.input = section("replace", "no boundary again")});
		test.same("replace --stdin without the boundary again exits 1", once.exit, 1);
		test.check("a replace with no with-section is explained", once.exit == 1 && hasInAnyCase(once.errors, "with"),
			once.all());
		test.same("replace --stdin with an empty first line exits 1",
			test.ft({"batch", "sep.txt"}, {.input = "\nsearch\n\nMARKER\n"}).exit, 1);
		test.same("replace --stdin rejects the retired --sep flag",
			test.ft({"batch", "--sep", "x", "sep.txt"}, {.input = "x\na\nx\nb\n"}).exit, 1);
		test.same("an unpaired trailing segment is rejected",
			test.ft({"batch", "sep.txt"}, {.input = replacing("abc", "X") + section("replace", "leftover")}).exit, 1);

		checkRefusal(test, "F: the legacy form is refused with guidance", {.file = "f3.txt", .content = "old\n",
			.payload = "old\n--ft--\nnew\n", .exit = 1, .words = "boundary"});
		test.same("F: the legacy form writes nothing", test.read("f3.txt"), "old\n");
		checkRefusal(test, "the retired legacy separator is refused", {.file = "bl3.txt", .content = "old\n",
			.payload = "old\n--ft--\nnew\n", .exit = 1});
		checkRefusal(test, "F: an undeclared boundary is explained", {.file = "f4.txt", .content = "x\n",
			.payload = "by dollar. **Matured cohorts only**\nmore text\n", .exit = 1, .words = "boundary"});
		checkRefusal(test, "an unknown directive is named", {.file = "m5.txt", .content = "new\n",
			.payload = section("frobnicate", "new") + section("with", "x"), .exit = 1, .words = "frobnicate"});
	}

	// A short boundary is likelier to stand in the content too.
	void shortBoundaries(testCase& test) {
		const programAnswer bare = checkRefusal(test, "a short boundary is rejected", {.file = "bl.txt", .content = "alpha\n",
			.payload = "@@b@@\nalpha\n@@b@@\nbeta\n", .exit = 1});
		test.check("the short-boundary error says how long it must be", regex::matches("~\\d+ characters~", bare.errors),
			bare.errors);
		test.check("the error suggests a usable boundary", bare.complains("@@ft-"), bare.errors);
		test.same("a short boundary writes nothing", test.read("bl.txt"), "alpha\n");
		checkEdit(test, "a long boundary is accepted", {.file = "bl.txt", .before = "alpha\n",
			.payload = withBoundary("@@ft-boundary-ok@@", replacing("alpha", "beta")), .after = "beta\n"});
		checkRefusal(test, "batch rejects a short boundary too", {.file = "bl2.txt", .content = "one\n",
			.payload = "@@x@@\none\n@@x@@\ntwo\n", .exit = 1});

		const programAnswer clean = checkEdit(test, "short boundary with a clean parse is accepted", {.file = "rb1.txt",
			.before = "alpha\nbeta\ngamma\n", .payload = withBoundary("@@b9@@", replacing("beta", "BETA") + END),
			.after = "alpha\nBETA\ngamma\n"});
		test.check("short boundary acceptance announces itself", clean.says("shorter"), clean.output);
		test.write("rb2.txt", "alpha\n");
		const programAnswer collision = test.ft({"batch", "rb2.txt"},
			{.input = "@@b9@@ replace\nalpha\n@@b9@@ with\n@@b9@@ oops content line\n@@b9@@\n"});
		test.check("short boundary colliding with content surfaces the real error + a short-boundary note",
			collision.exit == 1 && hasAll(collision.errors, {"unknown command 'oops'", "appears in your content"}),
			collision.all());
		test.same("short-boundary collision writes nothing", test.read("rb2.txt"), "alpha\n");
	}

	// The boundary lines of such a payload are still boundaries, and no content.
	void crlfPayload(testCase& test) {
		const programAnswer answer = checkEdit(test, "CRLF batch input edits cleanly", {.file = "stdin.txt",
			.before = "first\nsecond\nthird\n", .payload = text::replace("\n", "\r\n", replacing("second", "SECOND") + END),
			.after = "first\nSECOND\nthird\n"});
		test.check("CRLF batch input needs no loose match", !answer.says("ignoring whitespace"), answer.output);
	}

	const testGroup GROUP("unit", {{"batch boundaries", boundaries}, {"batch without a boundary", withoutBoundary},
		{"batch with a short boundary", shortBoundaries}, {"batch with a CRLF payload", crlfPayload}});
}
