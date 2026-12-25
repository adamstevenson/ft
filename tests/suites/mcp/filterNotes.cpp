// A filter used to pick files says that it picks lines, and a doubled filter is read as one.
#include "mcpCalls.h"
#include "regex.h"

namespace {
	using mcpCalls::basedTools;

	const Json MEDIA = Json::list({"media"});

	// Three photos of the same bytes, two logos, two texts and a film.
	void writeMedia(testCase& test) {
		for(const std::string photo : {"2025/beach.jpg", "2026/beach-copy.JPG", "albums/IMG_0412.jpg"}) {
			test.write("media/" + photo, text::repeat("a", 20480));
		}
		for(const std::string logo : {"2026/logo.png", "press/logo-final.png"}) {
			test.write("media/" + logo, text::repeat("b", 9000));
		}
		for(const std::string document : {"docs/a.txt", "docs/b.txt"}) {
			test.write("media/" + document, text::repeat("c", 5000));
		}
		test.write("media/2025/river.mp4", text::repeat("d", 50000));
	}

	mcpClient::reply duplicates(testCase& test, const std::string& filter) {
		return basedTools(test).call("ft_hash", {{"paths", MEDIA}, {"compare", true}, {"filter", filter}});
	}

	void patternOfNames(testCase& test) {
		writeMedia(test);
		mcpClient::reply run = duplicates(test, R"(\\.(jpg|png|mp4)$)");
		test.check("a filter with doubled backslashes that kept nothing is read with them as one, and says so", !run.isError
			&& run.says("filter kept 2 of ") && run.says(R"((read \\. as \.: the pattern had doubled backslashes))")
			&& run.says("logo-final.png") && !run.says("a.txt"), run.text);
		test.check("a filter shaped as a file-name regex says it picks lines, not files, "
			"and names the parameter that picks files",
			run.says("note: filter picks result lines, not files: the counts above cover every file; "
				"iname=\"*.jpg,*.png,*.mp4\" picks files by name"), run.text);
		run = duplicates(test, R"(\.(gif|bmp)$)");
		test.check("a filter that kept nothing says the first line counts the whole result", !run.isError
			&& regex::matches("~\\nfilter kept 0 of \\d+ lines; the first line counts the whole result, "
				"before the filter\\n~", run.text)
			&& run.says("iname=\"*.gif,*.bmp\" picks files by name"), run.text);
		run = duplicates(test, R"(\\.[Jj][Pp][Gg]$|\\.[Mm][Pp]4$)");
		test.check("a doubled filter of extension classes is a file-name regex whose globs are named generally", !run.isError
			&& run.says("filter kept 1 of ")
			&& run.says("the counts above cover every file; name and iname globs pick files by name"), run.text);
	}

	void patternOfLines(testCase& test) {
		writeMedia(test);
		const basedTools tools(test);
		mcpClient::reply run = duplicates(test, "identical");
		test.check("a filter that keeps lines and is no file-name regex has no file note",
			!run.isError && !run.says("picks result lines") && !run.says("before the filter"), run.text);
		run = tools.call("ft_find", {{"paths", MEDIA}, {"filter", "^IMG_\\d+"}});
		test.check("a filter that kept nothing but matches a file name in the result points at the name regex", !run.isError
			&& run.says("note: filter picks result lines, not files: the counts above cover every file; "
				"regex=\"^IMG_\\d+\" picks files by name"), run.text);
		run = tools.call("ft_tally", {{"files", Json::list({"media/docs/a.txt"})}, {"filter", R"(\.jpg$)"}});
		test.check("a tool that picks no files has no file note", !run.says("picks result lines"), run.text);
	}

	const testGroup GROUP("mcp", {{"a filter shaped as a file name", patternOfNames},
		{"a filter of lines", patternOfLines}});
}
