#include "codeReview.h"

#include "encoding.h"
#include "hookSettings.h"
#include "process.h"
#include "toolMentions.h"

namespace {
	const std::string MODEL = "haiku";
	constexpr double TIMEOUT = 180;

	// So that the reviewer can find code the change does not show, and change nothing.
	const std::string LOOKUP_TOOLS = "mcp__ftmcp__ft_def mcp__ftmcp__ft_grep mcp__ftmcp__ft_show mcp__ftmcp__ft_outline "
		"mcp__ftmcp__ft_index";

	// Every tool that can change a file, a process or a server, or run code, refused whatever the user's settings allow.
	// The hooks suite fails when ft-mcp serves a tool that is neither here nor known to read only.
	const std::string EDITING_TOOLS = "Bash Edit Write MultiEdit NotebookEdit"
		" mcp__ftmcp__ft_batch mcp__ftmcp__ft_write mcp__ftmcp__ft_rm mcp__ftmcp__ft_replace"
		" mcp__ftmcp__ft_mv mcp__ftmcp__ft_cp mcp__ftmcp__ft_mkdir mcp__ftmcp__ft_chmod"
		" mcp__ftmcp__ft_link mcp__ftmcp__ft_encoding mcp__ftmcp__ft_archive mcp__ftmcp__ft_snapshot"
		" mcp__ftmcp__ft_tmp mcp__ftmcp__ft_git mcp__ftmcp__ft_kill mcp__ftmcp__ft_http"
		" mcp__ftmcp__ft_run mcp__ftmcp__ft_exec mcp__ftmcp__ft_test mcp__ftmcp__ft_job"
		" mcp__ftmcp__ft_each mcp__ftmcp__ft_retry mcp__ftmcp__ft_pipe mcp__ftmcp__ft_rs";

	// What the reviewer is told before the Review Pass.
	const std::string INSTRUCTIONS = R"(You are a code gate reviewing someone else's change. The author cannot grade
their own work, which is why you exist. Be specific and brief.

You are shown the WHOLE change at once, as a JSON document whose files list has one
entry per file it touches: file (its absolute path) and content. When content is a
diff, a file small enough comes WHOLE with its changes inline (+ added, - removed,
space unchanged), and a larger one as each change with its whole enclosing function.
A file marked (parts of the file) is long: its lines stand as N:text around what was
written, and ... stands for lines left out. A part may begin or end inside a function,
which is whole in the file, so that is never a fault.
Judge it as one change. A test, caller or definition in another entry counts: look
there before saying something is missing.

Code outside these entries is NOT shown. )";

	const std::string VERDICT_RULES = R"(A claim you cannot check is a warning, never a reason to BLOCK.

Answer in the JSON your output schema asks for: verdict PASS or BLOCK; findings, the
problems that block, each with its path, its line when you know it, and the
problem; warnings, the same for what does not block; checked, what you looked up
and found fine.

BLOCK only for correctness or security: a bug, a regression, a guard or rotation
removed, a silent failure, a failure that is not checked and does harm, an ordinary
failure that crashes the program, a retry that never ends or repeats what is not safe
to repeat, data loss, an injection, a broken invariant, a comment that now states
something false about the code.
Do NOT block for style or taste, nor for an exception where a return code would do.
Put those under warnings and PASS.

Look for, and name when they fail:
)";

	const std::string CHANGE_HEADING = "\nTHE CHANGE:\n\n";

	// The tools the reviewer can look code up with, those the user left on.
	std::string wayToLookUp() {
		const std::string tools = toolMentions::advice("", ", ", {"ft_def (a named declaration)",
			"ft_grep (where a name is used)", "ft_show (a file or a range)"});
		if(tools.empty()) return "";
		return "You have read-only tools for the rest,\ntaking the absolute paths from the files list: " + tools
			+ ".\nBefore saying a function, constant, caller or test is missing, look it up. ";
	}

	Json listOf(const Json& items) {
		return Json::object({{"type", "array"}, {"items", items}});
	}

	// The shape the reviewer has to answer in.
	Json reviewSchema() {
		const Json text = Json::object({{"type", "string"}});
		const Json note = Json::object({{"type", "object"}, {"additionalProperties", false},
			{"required", Json::list({"path", "problem"})},
			{"properties", Json::object({{"path", text}, {"line", Json::object({{"type", "integer"}})}, {"problem", text}})}});
		const Json verdict = Json::object({{"type", "string"}, {"enum", Json::list({"PASS", "BLOCK"})}});
		return Json::object({{"type", "object"}, {"additionalProperties", false},
			{"required", Json::list({"verdict", "findings", "warnings", "checked"})},
			{"properties", Json::object({{"verdict", verdict}, {"findings", listOf(note)}, {"warnings", listOf(note)},
				{"checked", listOf(text)}})}});
	}

	// {"files": [{"file", "content"}]}, less the empty ones; '' when none is left.
	std::string changesetOf(const std::vector<codeReview::chunk>& chunks) {
		Json files = Json::list();
		for(const auto& [label, body] : chunks) {
			if(text::trim(body).empty()) continue;
			files.push(Json::object({{"file", label}, {"content", text::trimRight(body)}}));
		}
		if(files.size() == 0) return "";
		return Json::object({{"files", files}}).encoded({.pretty = true, .bareSlashes = true, .bareUnicode = true,
			.replacesInvalid = true}).value_or("");
	}

	// A line each: "- path:line: problem".
	std::string listed(const Json& notes) {
		Strings lines;
		for(const Json& note : notes.items()) {
			std::string where = note["path"].text();
			if(note.has("line")) where += ":" + std::to_string(note["line"].integer());
			lines.push_back("- " + where + ": " + note["problem"].text());
		}
		return text::join("\n", lines);
	}

	std::string findingsIn(const Json& review) {
		std::string words = "VERDICT: BLOCK\n" + listed(review["findings"]);
		const std::string warnings = listed(review["warnings"]);
		if(!warnings.empty()) words += "\n\nWARNINGS:\n" + warnings;
		return words;
	}

	// What the reviewer wrote. The change is its stdin, since a whole one outgrows a command line long before it outgrows
	// the model.
	std::string replyTo(const std::string& changeset) {
		return process::run({
			.command = {"claude", "-p", "--model", MODEL, "--allowedTools", LOOKUP_TOOLS, "--disallowedTools", EDITING_TOOLS,
				"--output-format", "json", "--json-schema", reviewSchema().plain()},
			.input = INSTRUCTIONS + wayToLookUp() + VERDICT_RULES + hookSettings::reviewPass() + CHANGE_HEADING + changeset,
			.timeout = TIMEOUT,
			.leadsGroup = true,
		}).output;
	}
}

codeReview::outcome codeReview::of(const std::vector<chunk>& chunks) {
	outcome result;
	const std::string changeset = changesetOf(chunks);
	if(changeset.empty()) return result;
	const std::optional<Json> review = reviewIn(replyTo(changeset));
	if(!review) {
		for(const auto& [label, body] : chunks) result.unreviewed.push_back(label);
		return result;
	}
	if((*review)["verdict"].textView() != "BLOCK") return result;
	result.isBlocked = true;
	result.findings = findingsIn(*review);
	return result;
}

std::string codeReview::clippedLine(const std::string& line, std::size_t most) {
	if(line.size() <= most) return line;
	const std::string shown(encoding::wholeCharacters(std::string_view(line).substr(0, most)));
	return shown + "... (" + std::to_string(line.size() - shown.size()) + " more bytes)";
}

std::optional<Json> codeReview::reviewIn(const std::string& reply) {
	const Json answer = Json::parse(reply).value;
	if(!answer.isObject() || answer["is_error"].truthy()) return std::nullopt;
	const Json review = answer["structured_output"];
	if(!text::isOneOf(review["verdict"].textView(), {"PASS", "BLOCK"})) return std::nullopt;
	return review;
}
