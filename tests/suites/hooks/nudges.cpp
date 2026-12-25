// ft-hook's two nudges after a call: ftNudge towards one call for many files, cleanCodeNudge towards the review pass.
#include "hookChecks.h"
#include "reviewPass.h"

namespace {
	const Strings FT_NUDGE = {"ftNudge"};
	const Strings CODE_NUDGE = {"cleanCodeNudge"};
	const std::string COMMENTS = "\t// one\n\t// two\n\t// three\n\t// four\n\t// five\n\t// six\n\t$x = 1;";
	const std::string DRY = R"({"status":"success","dry":true,"would_write":[{"file":"/t/a.php"}]})";

	hookChecks started(testCase& test) {
		return hookChecks(test, {builtPrograms::path("ft-hook")});
	}

	Json smallEdit() {
		return hookChecks::replacing("x", "y");
	}

	Json editOf(const std::string& path, const std::string& session) {
		return hookChecks::ftCall("ft_batch", Json::object({{path, smallEdit()}}), session);
	}

	Json readOf(const std::string& path, const std::string& session) {
		return hookChecks::ftCall("ft_show", Json::object({{"file", path}}), session);
	}

	Json readFrom(const std::string& base, const std::string& session) {
		return hookChecks::ftCall("ft_show", Json::object({{"base", base}, {"file", "a.php"}}), session);
	}

	Json searchOf(const std::string& path, const std::string& session) {
		return hookChecks::ftCall("ft_grep", Json::object({{"files", Json::list({path})}, {"pattern", "x"}}), session);
	}

	void oneEditAfterAnother(testCase& test) {
		const hookChecks checks = started(test);
		checks.isQuiet("a first edit is no news", FT_NUDGE, editOf("/t/a.php", "edits"));
		checks.says("a second one soon after is", FT_NUDGE, editOf("/t/b.php", "edits"), "ONE ft_batch");
		checks.isQuiet("once a session", FT_NUDGE,
			hookChecks::ftCall("ft_write", Json::object({{"file", "/t/c.php"}, {"content", "x"}}), "edits"));
		for(const std::string tool : {"ft_outline", "ft_run"}) {
			checks.isQuiet("there is nothing to say of " + tool, FT_NUDGE,
				hookChecks::ftCall(tool, Json::object({{"file", "/t/a.php"}}), "edits"));
		}
		checks.isQuiet("nor in a call without a session", FT_NUDGE, editOf("/t/a.php", ""));
	}

	void oneReadAfterAnother(testCase& test) {
		const hookChecks checks = started(test);
		checks.isQuiet("a first read of one file is no news", FT_NUDGE, readOf("/t/a.php", "reads"));
		checks.says("a second read of one is", FT_NUDGE, readOf("/t/b.php", "reads"), "files=[");
		const Json reads = Json::list({Json::object({{"file", "/t/a.php"}}), Json::object({{"file", "/t/b.php"}})});
		const Json files = Json::list({"/t/a.php", "/t/b.php"});
		const std::vector<std::pair<std::string, Json>> inputs = {{"files", Json::object({{"files", files}})},
			{"reads", Json::object({{"reads", reads}})}, {"files as text", Json::object({{"files", files.plain()}})},
			{"reads as text", Json::object({{"reads", reads.plain()}})}};
		for(const auto& [what, several] : inputs) {
			const std::string session = "several-" + what;
			checks.isQuiet("a read of several with " + what + " is as it should be", FT_NUDGE,
				hookChecks::ftCall("ft_show", several, session));
			checks.isQuiet("and so is one of another file after " + what, FT_NUDGE, readOf("/t/c.php", session));
			checks.says("an edit of a file read with " + what + " is told of the read", FT_NUDGE,
				hookChecks::ftCall("ft_batch", Json::object({{"/t/b.php", smallEdit().plain()}}), session), "straight to ft_batch");
		}
		checks.isQuiet("an edit of a file that was not read is not", FT_NUDGE, editOf("/t/new.php", "unread"));
	}

	void adviceToUseAToolThatIsOff(testCase& test) {
		const hookChecks checks = started(test);
		test.write("home/.config/ft/config.json", R"({"tools":{"off":["grep"]}})");
		checks.isQuiet("a first read is no news", FT_NUDGE, readOf("/t/a.php", "off"));
		checks.isQuiet("nor is a second one when the advice names a tool that is off", FT_NUDGE, readOf("/t/b.php", "off"));
		checks.isQuiet("nor is an edit after them", FT_NUDGE, editOf("/t/a.php", "off"));
		checks.says("advice that names none is given", FT_NUDGE, editOf("/t/b.php", "off"), "ONE ft_batch");
	}

	void editsThatWroteNothing(testCase& test) {
		const hookChecks checks = started(test);
		const std::vector<std::pair<std::string, std::string>> answers = {
			{"refused", R"({"status":"failure","written":[],"failed":[{"file":"/t/a.php"}]})"}, {"dry", DRY},
			{"dry with notes", "note: before\n" + DRY + "\nnote: after"}};
		for(const auto& [what, answer] : answers) {
			const std::string session = "tried-" + what;
			checks.isQuiet("a call that was " + what + " is no edit", FT_NUDGE,
				hookChecks::ftCall("ft_batch", Json::object({{"/t/a.php", smallEdit()}}), session, answer));
			checks.isQuiet("so the one after it is the first, " + what, FT_NUDGE, editOf("/t/a.php", session));
		}
	}

	void searchesBeforeEditsAndReads(testCase& test) {
		const hookChecks checks = started(test);
		checks.answerTo(FT_NUDGE, searchOf("/t/a.php", "searched"));
		checks.isQuiet("an edit after a search is what is asked for", FT_NUDGE, editOf("/t/a.php", "searched"));
		checks.answerTo(FT_NUDGE, searchOf("/t/a.php", "one-by-one"));
		checks.says("a search of one file is a read of one", FT_NUDGE, readOf("/t/b.php", "one-by-one"), "files=[");
		const std::vector<std::pair<std::string, Json>> wide = {
			{"a folder", Json::object({{"files", Json::list({test.folder()})}})},
			{"a tree", Json::object({{"files", Json::list({"/t/src"})}, {"recursive", true}})},
			{"a glob", Json::object({{"files", Json::list({"/t/src/*.php"})}})}};
		for(const auto& [what, input] : wide) {
			checks.isQuiet("a search of " + what, FT_NUDGE, hookChecks::ftCall("ft_grep", input, "grep-" + what));
			checks.isQuiet("is no read of one file: " + what, FT_NUDGE, readOf("/t/b.php", "grep-" + what));
		}
	}

	void namesUnderABase(testCase& test) {
		const hookChecks checks = started(test);
		checks.answerTo(FT_NUDGE, readFrom("/t", "based"));
		checks.says("a file read from a base is known when it is edited", FT_NUDGE, editOf("/t/a.php", "based"),
			"straight to ft_batch");
		checks.answerTo(FT_NUDGE, readFrom("/t", "two-bases"));
		checks.says("one name under two bases is two files", FT_NUDGE, readFrom("/u", "two-bases"), "files=[");
	}

	// Its list of ops comes as JSON text.
	Json codeEdit(const std::string& path, const std::string& with, const std::string& session) {
		return hookChecks::ftCall("ft_batch", Json::object({{path, hookChecks::replacing("x", with).plain()}}), session);
	}

	void aReviewPassOfOnesOwn(testCase& test) {
		const hookChecks checks = started(test);
		test.write("home/.config/ft/review-pass.md", "- a query in a loop\n");
		checks.says("it takes the place of the built-in one", CODE_NUDGE, codeEdit("/t/a.php", "\t$x = 1;", "own"),
			"Look for:\n- a query in a loop\nState any rule");
		test.write("moved/ft/review-pass.md", "- a query without a limit\n");
		testEnvironment::set("XDG_CONFIG_HOME", test.pathOf("moved"));
		checks.says("wherever the settings are", CODE_NUDGE, codeEdit("/t/a.php", "\t$x = 1;", "moved"), "without a limit");
		test.write("moved/ft/review-pass.md", "\n");
		checks.says("but an empty one does not", CODE_NUDGE, codeEdit("/t/a.php", "\t$x = 1;", "empty"), REVIEW_PASS);
	}

	void editsOfCode(testCase& test) {
		const hookChecks checks = started(test);
		checks.says("the first edit of code is told of the review pass", CODE_NUDGE,
			codeEdit("/t/a.php", "\t$x = 1;", "first"), "Review Pass");
		checks.says("with the list the reviewer is given", CODE_NUDGE, codeEdit("/t/a.php", "\t$x = 1;", "list"),
			REVIEW_PASS);
		checks.isQuiet("once a session", CODE_NUDGE, codeEdit("/t/a.php", "\t$y = 2;", "first"));
		Json tried = codeEdit("/t/a.php", "\t$x = 1;", "tried");
		tried["tool_response"] = Json::list({Json::object({{"type", "text"}, {"text", DRY}})});
		checks.isQuiet("a dry run is no first edit", CODE_NUDGE, tried);
		checks.says("which is still to come", CODE_NUDGE, codeEdit("/t/a.php", "\t$x = 1;", "tried"), "Review Pass");
		for(const std::string path : {"/t/a.md", "/t/bin/tool"}) {
			checks.isQuiet(path + " is no code", CODE_NUDGE, codeEdit(path, COMMENTS, "none"));
		}
		checks.says("C++ is code", CODE_NUDGE, codeEdit("/t/a.cpp", "\tint x = 1;", "cpp"), "Review Pass");
	}

	void commentsCounted(testCase& test) {
		const hookChecks checks = started(test);
		checks.says("an edit that is mostly comment is counted back", CODE_NUDGE, codeEdit("/t/a.php", COMMENTS, "comments"),
			"6 comment lines to 1 of code");
		checks.says("a new file too", CODE_NUDGE,
			hookChecks::ftCall("ft_write", Json::object({{"file", "/t/n.php"}, {"content", COMMENTS}}), "new"),
			"mostly comment");
		checks.says("two comments over a line are none too many", CODE_NUDGE,
			codeEdit("/t/a.php", "\t// why\n\t// so\n\t$x = 1;", "small"), "Review Pass");
		checks.says("nor the ids of a style sheet", CODE_NUDGE,
			codeEdit("/t/a.css", text::repeat("#header { color: red; }\n", 8), "ids"), "Review Pass");
		checks.says("and its # lines are no comments", CODE_NUDGE,
			codeEdit("/t/a.h", text::repeat("#include <vector>\n", 6) + "int x;", "includes"), "Review Pass");
		checks.says("nor are lines that write through a pointer", CODE_NUDGE,
			codeEdit("/t/a.c", text::repeat("\t*item = 1;\n", 8), "pointers"), "Review Pass");
		checks.says("nor attributes in PHP", CODE_NUDGE,
			codeEdit("/t/a.php", text::repeat("\t#[Pure]\n", 8), "attributes"), "Review Pass");
		checks.says("but those of a block comment are", CODE_NUDGE,
			codeEdit("/t/a.c", "/*\n" + text::repeat(" * why\n", 6) + " */", "block"), "8 comment lines to 0 of code");
	}

	const testGroup GROUP("hooks", {{"a review pass of one's own", aReviewPassOfOnesOwn},
		{"one edit after another", oneEditAfterAnother},
		{"one read after another", oneReadAfterAnother}, {"edits that wrote nothing", editsThatWroteNothing},
		{"advice to use a tool that is off", adviceToUseAToolThatIsOff},
		{"searches before edits and reads", searchesBeforeEditsAndReads}, {"names under a base", namesUnderABase},
		{"edits of code", editsOfCode}, {"comments counted", commentsCounted}});
}
