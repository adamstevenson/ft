// What ft_batch says beside its verdict: the edits left out of a batch sent again after a refusal, and what to check in
// an edit that moves lines, adds a method or is spaced unlike its file.
#include "mcpCalls.h"

namespace {
	using mcpCalls::basedTools;
	using mcpCalls::firstLineOf;
	using mcpCalls::sessionTexts;
	using mcpCalls::shown;
	using mcpCalls::textAt;

	const std::string SUCCESS = "{\"status\":\"success\"";

	Json edit(const std::string& anchor, const std::string& with) {
		return Json::object({{"op", "replace"}, {"anchor", anchor}, {"with", with}});
	}

	const Json ALPHA = edit("alpha", "ALPHA");
	const Json BETA = edit("beta", "beta\nadded");
	const Json GAMMA = edit("gamma", "GAMMA");
	const Json MISTYPED_GAMMA = edit("gama", "GAMMA");
	const Json REFUSED_BATCH = Json::list({ALPHA, BETA, MISTYPED_GAMMA});

	mcpCalls::toolCall batchOn(const std::string& folder, const Json& edits) {
		return {"ft_batch", Json::object({{"base", folder}, {"list.txt", edits}})};
	}

	// The replies of one session to these batches, on one fresh file of four lines.
	Strings batchTexts(testCase& test, const std::vector<Json>& batches) {
		const std::string folder = test.newFolder();
		test.write(folder + "/list.txt", "alpha\nbeta\ngamma\ndelta\n");
		std::vector<mcpCalls::toolCall> calls;
		for(const Json& edits : batches) calls.push_back(batchOn(folder, edits));
		return sessionTexts(calls, folder);
	}

	void editsLeftOut(testCase& test) {
		Strings texts = batchTexts(test, {REFUSED_BATCH, Json::list({GAMMA}), Json::list({edit("delta", "DELTA")})});
		const std::string second = textAt(texts, 1);
		test.check("a batch sent again with only the edit that missed names the edits still not made, before its verdict",
			texts.size() == 3 && text::startsWith(second, "note: ")
			&& text::contains(second, "left out 2 edits of it that the file still lacks, at 'alpha', 'beta'; ")
			&& text::contains(second, "\"status\":\"success\""), shown(texts));
		test.check("and names them once", text::startsWith(textAt(texts, 2), SUCCESS), shown(texts));
		texts = batchTexts(test, {REFUSED_BATCH, Json::list({MISTYPED_GAMMA}), Json::list({GAMMA})});
		test.check("edits left out are kept over a second refusal",
			texts.size() == 3 && text::contains(textAt(texts, 2), "at 'alpha', 'beta'; "), shown(texts));
		texts = batchTexts(test, {REFUSED_BATCH, Json::list({ALPHA, BETA})});
		test.check("an anchor that was never found is among them",
			text::contains(textAt(texts, 1), "left out 1 edit of it that the file still lacks, at 'gama'; "), shown(texts));

		const std::string folder = test.newFolder();
		test.write(folder + "/list.txt", "alpha\nbeta\n");
		const Json byRegex = edit("^alpha$", "ALPHA").with(Json::object({{"regex", true}}));
		const Json missing = Json::object({{"op", "delete"}, {"anchor", "missing text"}});
		texts = sessionTexts({batchOn(folder, Json::list({byRegex, missing})),
			batchOn(folder, Json::list({edit("beta", "BETA")}))}, folder);
		test.check("so is an edit by a pattern", text::contains(textAt(texts, 1),
			"left out 2 edits of it that the file still lacks, at regex /^alpha$/, 'missing text'; "), shown(texts));
	}

	void nothingLeftOut(testCase& test) {
		Strings texts = batchTexts(test, {REFUSED_BATCH, Json::list({ALPHA, edit("beta", "beta\nadded otherwise"), GAMMA})});
		test.check("a batch sent again whole gets no such note, though a replacement changed",
			texts.size() == 2 && text::startsWith(textAt(texts, 1), SUCCESS), shown(texts));
		texts = batchTexts(test, {REFUSED_BATCH, Json::list({edit("alpha\nbeta\ngamma", "ALPHA\nbeta\nadded\nGAMMA")})});
		test.check("one edit that takes in all of the refused ones leaves nothing out",
			texts.size() == 2 && text::startsWith(textAt(texts, 1), SUCCESS), shown(texts));
	}

	// The reply to a last edit of a file whose content is another than the one the batch before was refused on.
	std::string textAfter(testCase& test, const std::vector<mcpCalls::toolCall>& changes) {
		const std::string folder = test.newFolder();
		test.write(folder + "/list.txt", "alpha\nbeta\ngamma\ndelta\n");
		test.write(folder + "/other.txt", "alpha\nand more\n");
		test.write(folder + "/new/list.txt", "alpha\nin a folder\n");
		std::vector<mcpCalls::toolCall> calls = {batchOn(folder, REFUSED_BATCH)};
		calls.insert(calls.end(), changes.begin(), changes.end());
		calls.push_back({"ft_write", Json::object({{"file", "last.txt"}, {"content", "x\n"}})});
		calls.push_back(batchOn(folder, Json::list({Json::object({{"op", "replace"}, {"anchor", "^(and|in|one).*"},
			{"with", "edited"}, {"regex", true}})})));
		return textAt(sessionTexts(calls, folder), calls.size() - 1);
	}

	void contentReplaced(testCase& test) {
		const Json whole = Json::object({{"file", "list.txt"}, {"content", "alpha\none line\n"}, {"force", true}});
		std::string text = textAfter(test, {{"ft_write", whole}});
		test.check("edits refused on a file that was then written whole are not missed",
			text::startsWith(text, SUCCESS), text);
		text = textAfter(test, {{"ft_cp", Json::object({{"from", "other.txt"}, {"to", "list.txt"}, {"force", true}})}});
		test.check("nor on one that another was copied over", text::startsWith(text, SUCCESS), text);
		const Json moves = Json::list({Json::object({{"from", "new/list.txt"}, {"to", "."}})});
		text = textAfter(test, {{"ft_mv", Json::object({{"moves", moves}, {"force", true}})}});
		test.check("or moved into the place of", text::startsWith(text, SUCCESS), text);
		text = textAfter(test, {{"ft_rm", Json::object({{"files", "list.txt"}})},
			{"ft_exec", Json::object({{"command", "python3"},
				{"args", Json::list({"-c", "open('list.txt', 'w').write('alpha\\none line\\n')"})}})}});
		test.check("or on one that went and came again", text::startsWith(text, SUCCESS), text);
	}

	const std::string REMOVE_ITEM = "\tpublic function removeItem($sku)\n\t{\n\t\tunset($this->items[$sku]);\n\t}";
	const std::string CALC_TOTAL = "\tpublic function calcTotal()\n\t{\n\t\t$total = 0;\n"
		"\t\tforeach ($this->items as $item) {\n\t\t\t$total += $item['price'];\n\t\t}\n\t\treturn $total;\n\t}";

	// A successful reply is its JSON line, then any note.
	void movedAndAdded(testCase& test) {
		if(process::find("php").empty()) return;
		test.write("src/Cart.php", "<?php\nclass Cart\n{\n" + REMOVE_ITEM + "\n\n" + CALC_TOTAL + "\n}\n");
		const basedTools tools(test);
		mcpClient::reply run = tools.call("ft_batch",
			{{"src/Cart.php", Json::list({edit(REMOVE_ITEM + "\n\n" + CALC_TOTAL, CALC_TOTAL + "\n\n" + REMOVE_ITEM)})}});
		test.check("a batch that moved unchanged lines names the move among what to check", !run.isError
			&& text::startsWith(run.text, SUCCESS) && run.says("\"check\":[\"L4-16 edit #1 moved 4 unchanged lines "
			"(public function removeItem($sku) …) from above public function calcTotal() to below it;"), run.text);
		run = tools.call("ft_batch", {{"dry", true}, {"src/Cart.php", Json::list({edit("\tpublic function calcTotal()\n",
			"\tpublic function subtotal()\n\t{\n\t\treturn 0;\n\t}\n\n\tpublic function calcTotal()\n")})}});
		const std::string verdict = firstLineOf(run);
		test.check("a batch that adds a method says where it landed among what to check, on the JSON line", !run.isError
			&& text::contains(verdict, "\"check\":[\"added subtotal() at L4, before calcTotal(), first in class Cart")
			&& !text::contains(verdict, "file state is current") && !run.says("\nnote: src/Cart.php: added"), run.text);
	}

	void spacedUnlikeTheFile(testCase& test) {
		test.write("braces.txt", text::repeat("if(a){\n}\n", 5) + "last\n");
		const mcpClient::reply run = basedTools(test).call("ft_batch",
			{{"braces.txt", Json::list({edit("last", "while(b) {\n}")})}});
		const std::string verdict = firstLineOf(run);
		test.check("and so does one that spaces its braces unlike the file, which is not called current", !run.isError
			&& text::contains(verdict, "\"check\":[\"L11 edit #1: it writes ') {' where this file has '){' 5 times")
			&& !text::contains(verdict, "file state is current") && !run.says("\nnote: braces.txt"), run.text);
	}

	const testGroup GROUP("mcp", {{"edits left out of a batch sent again", editsLeftOut},
		{"a batch sent again whole", nothingLeftOut}, {"edits refused on content that is gone", contentReplaced},
		{"lines moved and a method added", movedAndAdded},
		{"braces spaced unlike the file", spacedUnlikeTheFile}});
}
