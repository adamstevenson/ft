// What ft_batch does with the operations it is given, and what it answers when it refuses some of them.
#include "batchCalls.h"
#include "process.h"

namespace {
	using batchCalls::batch;
	using batchCalls::deleting;
	using batchCalls::replacing;
	using mcpSuite::callTool;
	using reply = mcpClient::reply;

	void phpFiles(testCase& test) {
		if(process::find("php").empty()) return;
		test.write("app.php", "<?php\n$total = 0;\n$other = 1;\n");
		reply run = batch(test.pathOf("app.php"), Json::list({replacing("$total = 0;", "$total = getTotal();")}));
		test.check("ft_batch applies a replace",
			!run.isError && text::contains(test.read("app.php"), "getTotal()"), run.text);
		test.check("ft_batch no longer returns a diff (trusts the note)", !run.says("\"diff\""), run.text);
		test.check("ft_batch returns success status", run.says("\"status\":\"success\""), run.text);

		test.write("a.php", "<?php\nalpha();\nbeta();\n");
		test.write("b.php", "<?php\ngamma();\n\ndelta();\n");
		run = callTool("ft_batch", Json::object({
			{test.pathOf("a.php"), Json::list({replacing("alpha();", "ALPHA();").with(Json::object({{"hint", 2}})),
				replacing("beta();", "beta();\nomega();")})},
			{test.pathOf("b.php"), Json::list({deleting("gamma();")})},
		}));
		test.check("ft_batch spans files atomically", !run.isError
			&& test.read("a.php") == "<?php\nALPHA();\nbeta();\nomega();\n" && test.read("b.php") == "<?php\n\ndelta();\n",
			run.text);

		// A notice ft prints on a loose match must not corrupt the JSON result or flag a successful batch as an error.
		test.write("looseb.php", "<?php\n\t\t\t$v = 1;\n");
		run = batch(test.pathOf("looseb.php"),
			Json::list({replacing("\t\t\t$v = 1;", "\t\t\t$v = 2;").with(Json::object({{"hint", 40}}))}));
		test.check("a stdout notice does not corrupt the JSON result", !run.isError && run.says("\"status\":\"success\"")
			&& test.read("looseb.php") == "<?php\n\t\t\t$v = 2;\n", run.text);

		test.write("bad.php", "<?php\n$ok = 1;\n");
		run = callTool("ft_batch", Json::object({{"allow_invalid", true},
			{test.pathOf("bad.php"), Json::list({replacing("$ok = 1;", "deliberately broken {{{")})}}));
		test.check("ft_batch allow_invalid overrides the syntax gate",
			!run.isError && text::contains(test.read("bad.php"), "broken {{{"), run.text);
	}

	void anchors(testCase& test) {
		test.write("same.txt", "value = 1\n");
		reply run = batch(test.pathOf("same.txt"),
			Json::list({replacing("value = 1", "value = 2"), replacing("value = 2", "value = 3")}));
		test.check("ft_batch applies same-line edits sequentially",
			!run.isError && test.read("same.txt") == "value = 3\n", run.text);
		test.write("la2.txt", "a\nb\nc\n");
		run = batch(test.pathOf("la2.txt"), Json::list({replacing("b", "X").with(Json::object({{"hint", 2}}))}));
		test.check("ft_batch anchor with a hint still works", !run.isError && test.read("la2.txt") == "a\nX\nc\n", run.text);

		// The payload cannot collide with the boundaries of ft's own input.
		const std::string bounded = "@@ft-9f3c1a77b204@@ replace\ninner text\n@@ft-9f3c1a77b204@@";
		test.write("d.txt", "target line\n");
		run = batch(test.pathOf("d.txt"), Json::list({replacing("target line", bounded)}));
		test.check("boundary-looking payload content applies verbatim",
			!run.isError && test.read("d.txt") == bounded + "\n", run.text);
	}

	void patterns(testCase& test) {
		const Json everywhere = Json::object({{"all", true}});
		const Json asPattern = Json::object({{"regex", true}});
		test.write("every.txt", "a b a\na\n");
		reply run = batch(test.pathOf("every.txt"), Json::list({replacing("a", "c").with(everywhere)}));
		test.check("all without regex takes every occurrence and tells the lines",
			!run.isError && test.read("every.txt") == "c b c\nc\n" && run.says("\"landed\":\"L1-2\""), run.text);
		run = batch(test.pathOf("every.txt"),
			Json::list({replacing("^c$", "d").with(asPattern).with(Json::object({{"hint", 2}}))}));
		test.check("a hint pins the line of a pattern", !run.isError && test.read("every.txt") == "c b c\nd\n", run.text);

		test.write("la4.txt", "keep\ndrop me\nkeep\n");
		run = batch(test.pathOf("la4.txt"), Json::list({deleting("^drop").with(asPattern)}));
		test.check("ft_batch delete by regex", !run.isError && test.read("la4.txt") == "keep\nkeep\n", run.text);
		test.write("la5.txt", "x\ndrop\ny\ndrop\n");
		run = batch(test.pathOf("la5.txt"), Json::list({deleting("^drop$").with(asPattern).with(everywhere)}));
		test.check("ft_batch delete regex all", !run.isError && test.read("la5.txt") == "x\ny\n", run.text);
	}

	void lineNumbers(testCase& test) {
		test.write("la.txt", "a\nb\nc\nd\n");
		reply run = batch(test.pathOf("la.txt"), Json::list({Json::object({{"op", "delete"}, {"start", 2}, {"end", 3}})}));
		test.check("ft_batch refuses line-range addressing and says to anchor", run.isError && run.says("not available")
			&& run.says("hint=") && test.read("la.txt") == "a\nb\nc\nd\n", run.text);
		test.write("la2.txt", "a\nb\nc\n");
		run = batch(test.pathOf("la2.txt"), Json::list({Json::object({{"op", "replace"}, {"end", 2}, {"with", "X"}})}));
		test.check("ft_batch refuses an end-only line address too",
			run.isError && test.read("la2.txt") == "a\nb\nc\n", run.text);
		test.write("la5.txt", "x\ny\n");
		run = batch(test.pathOf("la5.txt"), Json::list({replacing("x", "q").with(Json::object({{"start", 1}}))}));
		test.check("ft_batch rejects anchor mixed with line addressing",
			run.isError && text::contains(text::lower(run.text), "not available"), run.text);

		// Models send a stray start or at of null with an anchor: null counts as absent.
		test.write("nul.txt", "keep\ndrop me\nkeep\n");
		run = batch(test.pathOf("nul.txt"), Json::list({deleting("drop me").with(Json::object({{"start", nullptr}}))}));
		test.check("ft_batch: null start with an anchor is not line addressing",
			!run.isError && test.read("nul.txt") == "keep\nkeep\n", run.text);
		test.write("nul2.txt", "a\nb\n");
		run = batch(test.pathOf("nul2.txt"), Json::list({replacing("a", "X").with(Json::object({{"at", nullptr}}))}));
		test.check("ft_batch: null at with an anchor is not line addressing",
			!run.isError && test.read("nul2.txt") == "X\nb\n", run.text);
		test.check("ft_batch success carries the no-need-to-reread note", run.says("no need to Read it back"), run.text);
	}

	// A block delete leaves exactly one blank line between its neighbours however the anchor is written: an anchor that
	// ends with its own newline must not also take the blank line below it.
	void deletedBlocks(testCase& test) {
		if(process::find("php").empty()) return;
		const std::string before = "a();\n\nfunction b() {\n}\n\nc();\n";
		const std::string after = "a();\n\nc();\n";
		const std::vector<std::pair<std::string, std::string>> anchorsByForm = {
			{"leading and trailing newline", "\nfunction b() {\n}\n"},
			{"trailing newline", "function b() {\n}\n"},
			{"no newline", "function b() {\n}"},
		};
		for(const auto& [form, anchor] : anchorsByForm) {
			test.write("block.php", before);
			const reply run = batch(test.pathOf("block.php"), Json::list({deleting(anchor)}));
			test.check("ft_batch: deleting a block anchored with " + form + " leaves one blank line",
				!run.isError && test.read("block.php") == after, run.text + " | " + test.read("block.php"));
		}
		test.write("block.php", before);
		const reply run = batch(test.pathOf("block.php"), Json::list({replacing("\nfunction b() {\n}\n", "")}));
		test.check("ft_batch: an empty replace of a newline-wrapped block leaves one blank line",
			!run.isError && test.read("block.php") == after, test.read("block.php"));
	}

	void refusals(testCase& test) {
		test.write("c.php", "<?php\nreal();\n");
		reply run = batch(test.pathOf("c.php"), Json::list({replacing("imaginary();", "x();")}));
		test.check("a missed anchor is an error carrying ft diagnosis",
			run.isError && run.says("anchor not found"), run.text);
		test.check("a missed anchor writes nothing", test.read("c.php") == "<?php\nreal();\n");

		const std::string path = test.pathOf("e.php");
		test.write("e.php", "<?php\nkeep();\n");
		run = batch(path, Json::list({Json::object({{"op", "replace"}, {"anchor", "keep();"}})}));
		test.check("a replace without with is refused by its file and number, saying what needs none", run.isError
			&& run.says(path + " edit #1 (replace) needs a 'with' payload") && run.says("op=delete needs none"), run.text);
		run = callTool("ft_batch",
			Json::object({{"allow_invalid", Json::object({{path, Json::list({replacing("keep();", "kept();")})}})}}));
		test.check("one under allow_invalid is refused with where it belongs", run.isError
			&& run.says("allow_invalid takes true or false; the map of files found under it belongs at the top level"),
			run.text);
		run = callTool("ft_batch", Json::object());
		test.check("an empty batch is refused", run.isError);
		run = batch(path, Json::list({Json::object({{"op", "rename"}, {"anchor", "keep();"}, {"with", "x"}})}));
		test.check("an unknown op is refused", run.isError && run.says("rename"), run.text);
	}

	void dryRuns(testCase& test) {
		if(process::find("php").empty()) return;
		const std::string path = test.pathOf("e.php");
		test.write("e.php", "<?php\nkeep();\n");
		reply run = callTool("ft_batch", Json::object({{"dry", true},
			{path, Json::list({replacing("keep();", "changed();")})}}));
		test.check("dry run previews and writes nothing", !run.isError && run.says("\"dry\":true") && !run.says("\"written\"")
			&& !run.says("is current") && test.read("e.php") == "<?php\nkeep();\n", run.text);
		run = callTool("ft_batch", Json::object({{"dry", true},
			{"additionalProperties", Json::object({{path, Json::list({replacing("keep();", "kept();")})}})}}));
		test.check("a map of files under additionalProperties is taken as the map",
			!run.isError && run.says("\"would_write\":[{\"file\":\"" + path), run.text);
	}

	// A batch refused in part is no error, as no hook would check what it wrote; its first line says what is missing.
	void refusedInPart(testCase& test) {
		test.write("pf1.txt", "one\n");
		test.write("pf2.txt", "two\n");
		const std::string first = test.pathOf("pf1.txt");
		const std::string second = test.pathOf("pf2.txt");
		reply run = callTool("ft_batch",
			Json::object({{first, Json::list({replacing("one", "ONE")})}, {second, Json::list({replacing("nope", "X")})}}));
		test.check("ft_batch partial failure is no error and has status failure",
			!run.isError && run.says("\n{\"status\":\"failure\""), run.text);
		test.check("its first line names what was not written",
			text::startsWith(run.text, "REFUSED IN PART: NOTHING was written to " + second + "; "), run.text);
		test.check("ft_batch partial failure names written and failed files",
			run.says("pf1.txt") && run.says("pf2.txt"), run.text);
		test.check("ft_batch partial failure wrote the resolved file", test.read("pf1.txt") == "ONE\n");
		test.check("ft_batch partial failure left the missed file untouched", test.read("pf2.txt") == "two\n");
		run = callTool("ft_batch", Json::object({{"dry", true}, {first, Json::list({replacing("ONE", "one")})},
			{second, Json::list({replacing("nope", "X")})}}));
		test.check("a dry run that would be refused in part wrote nothing, so it is an error",
			run.isError && text::startsWith(run.text, "{\"status\":\"failure\",\"dry\":true"), run.text);

		test.write("blankKept.txt", "one\n\ntwo\n");
		test.write("tabs2.txt", "\tTWO\n");
		run = callTool("ft_batch", Json::object({
			{test.pathOf("blankKept.txt"), Json::list({replacing("one\n", "one\nadded\n\n")})},
			{test.pathOf("tabs2.txt"), Json::list({deleting("nowhere in it")})},
		}));
		test.check("ft_batch says what to check in the files it wrote when it refuses another", !run.isError
			&& run.says("\"check\":[\"L1-2 edit #1: ") && run.says("two blank lines in a row after 'added'"), run.text);
	}

	const testGroup GROUP("mcp", {{"edits of PHP files", phpFiles}, {"edits by their anchors", anchors},
		{"edits by a pattern or everywhere", patterns}, {"edits by line number", lineNumbers},
		{"deleted blocks", deletedBlocks},
		{"batches that are refused", refusals}, {"dry batches", dryRuns}, {"a batch refused in part", refusedInPart}});
}
