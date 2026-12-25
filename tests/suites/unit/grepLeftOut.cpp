// The matches a folder search leaves out, which ft grep counts and names: outside the folders or globs searched but
// inside the project, and in the files its include globs turned away.
#include "folderCalls.h"
#include "testCase.h"

namespace {
	const std::string LINES_OUTSIDE = "these match too, outside the folders searched:\n"
		"app/pages/[id].tsx:1:parseDuration('1s');\napp/pages/[id].tsx:2:";

	void writeProject(testCase& test) {
		test.write("src/time.ts", "export function parseDuration() {}\n");
		test.write("app/pages/[id].tsx", "parseDuration('1s');\nparseDuration('2s');\n");
		test.write("node_modules/lib/x.js", "parseDuration();\n");
	}

	programAnswer searched(const testCase& test, const std::string& pattern, const std::string& folder) {
		return folderCalls::ft(test, {"grep", "-r", pattern, folder});
	}

	void outsideOneFolder(testCase& test) {
		writeProject(test);
		const programAnswer run = searched(test, "parseDuration", "src");
		test.check("grep of a subfolder names the few matches outside it on its verdict line, bulky folders left out",
			run.exit == 0 && text::contains(run.verdict(), "; 2 more matching lines outside src, not counted here:"
				" app/pages/[id].tsx:1, app/pages/[id].tsx:2; add those folders to files to search them"), run.all());
		test.check("a search for one name shows the lines outside as well", run.says(LINES_OUTSIDE), run.output);
		const programAnswer more = searched(test, R"(function parseDuration|parseDuration\()", "src");
		test.check("a search for more than a name only tells where they are", more.exit == 0
			&& more.says("more matching lines outside src") && !more.says("these match too"), more.output);
		const programAnswer whole = searched(test, "parseDuration", test.folder());
		test.check("grep of the whole project has nothing outside to count", whole.exit == 0 && !whole.says("outside"),
			whole.output);
		const programAnswer none = searched(test, R"(parseDuration\('1)", "src");
		test.check("grep that finds nothing in a subfolder names the matches outside it", none.exit == 2
			&& text::contains(none.all(), "1 matching line outside src: app/pages/[id].tsx:1;"), none.all());
		const programAnswer baseless = test.ft({"grep", "-r", "parseDuration", test.pathOf("src")});
		test.check("with no base and no git, the working folder is the project the look outside walks", baseless.exit == 0
			&& baseless.says("2 more matching lines outside ")
			&& baseless.says(": app/pages/[id].tsx:1, app/pages/[id].tsx:2;"), baseless.all());
		test.write("src/use.ts", "parseDuration('3s');\n");
		const programAnswer calls = searched(test, R"(\bparseDuration\s*\()", "src");
		test.check("and so does one for the calls of a name", calls.says(LINES_OUTSIDE), calls.output);
	}

	void manyOutside(testCase& test) {
		writeProject(test);
		for(int number = 1; number <= 7; number++) {
			const std::string digit = std::to_string(number);
			test.write("app/more" + digit + ".ts", "parseDuration('" + digit + "s');\n");
		}
		const programAnswer some = searched(test, "parseDuration", "src");
		test.check("more matches outside than can be named are counted by folder", some.exit == 0
			&& some.says("9 more matching lines outside src, not counted here: app (7), app/pages (2);"), some.all());
		test.check("and their lines still shown", some.says("\napp/more7.ts:1:parseDuration('7s');\n"), some.output);
		test.write("app/many.ts", text::repeat("parseDuration('9s');\n", 9));
		const programAnswer many = searched(test, "parseDuration", "src");
		test.check("too many lines outside are only counted", many.says("18 more matching lines outside src")
			&& !many.says("these match too"), many.output);
	}

	// Files of the same format as a ** glob's count as asked for.
	void outsideGlobs(testCase& test) {
		test.write("web/src/lib/time.ts", "export function parseDuration() {}\n");
		test.write("web/src/lib/time.test.ts", "parseDuration('0s');\n");
		test.write("web/src/parts/Row.tsx", "parseDuration('1s');\n");
		test.write("web/src/parts/notes.md", "parseDuration() is used by Row.\n");
		test.write("web/app/[id].tsx", "parseDuration('2s');\n");
		const programAnswer run = folderCalls::ft(test, {"grep", "-r", "--exclude", "*.test.ts", R"(parseDuration\s*\()",
			"web/src/**/*.ts"});
		test.check("grep of a ** glob names the matches in files of its format that the glob does not reach, less those"
			" excluded", run.exit == 0 && text::contains(run.verdict(), "; 2 more matching lines outside web/src/**/*.ts, not"
			" counted here: web/app/[id].tsx:1, web/src/parts/Row.tsx:1;"), run.all());
		test.check("and shows them for a search for one name", run.says(
			"\nweb/app/[id].tsx:1:parseDuration('2s');\nweb/src/parts/Row.tsx:1:parseDuration('1s');\n"), run.output);
		const programAnswer oneFolder = searched(test, "parseDuration", "web/src/lib/*.ts");
		test.check("a glob of one folder is no search of a tree", oneFolder.exit == 0 && !oneFolder.says("outside"),
			oneFolder.output);
		const programAnswer names = searched(test, "parseDuration", "**/*.test.ts");
		test.check("a glob for more than an extension asks for those names alone", names.exit == 0 && !names.says("outside"),
			names.output);
		const programAnswer included = folderCalls::ft(test, {"grep", "-r", "--include", "*.ts", "parseDuration",
			"web/src/lib"});
		test.check("an include by extension takes the files of its format outside", included.says("2 more matching lines"
			" outside web/src/lib, not counted here: web/app/[id].tsx:1, web/src/parts/Row.tsx:1;"), included.output);
	}

	void turnedAwayByInclude(testCase& test) {
		test.write("web/lib/strings.ts", "export function slugify() {}\n");
		test.write("web/parts/Row.tsx", "import { slugify } from '../lib/strings';\nconst key = slugify('a');\n");
		test.write("web/parts/notes.md", "slugify is used by Row.\n");
		test.write("web/parts/logo.png", std::string("\x89PNG\r\n\x1a\n\0\0slugify\0", 18));
		const programAnswer run = folderCalls::ft(test, {"grep", "-r", "--include", "*.ts", "slugify", "web"});
		test.check("grep names the matches its include left out on its verdict line, with the globs to add, binary files"
			" skipped", run.exit == 0 && text::contains(run.verdict(), R"(; 3 more matching lines in files include="*.ts" left)"
			" out, not counted here: web/parts/Row.tsx:1, web/parts/Row.tsx:2, web/parts/notes.md:1; add *.md, *.tsx to include"
			" to search them"), run.all());
		const programAnswer all = folderCalls::ft(test, {"grep", "-r", "--include", "*.ts,*.tsx,*.md", "slugify", "web"});
		test.check("grep whose include turns no matching file away has no left-out note",
			all.exit == 0 && !all.says("left out"), all.all());
		const programAnswer none = folderCalls::ft(test, {"grep", "-r", "--include", "*.ts", R"(slugify\(')", "web"});
		test.check("grep that finds nothing under its include names the matches it left out", none.exit == 2
			&& text::contains(none.all(), R"(1 matching line in files include="*.ts" left out: web/parts/Row.tsx:2;)"),
			none.all());
		const programAnswer inverted = folderCalls::ft(test, {"grep", "-r", "-v", "--include", "*.ts", "slugify", "web"});
		test.check("an inverted grep has no left-out note", !text::contains(inverted.all(), "left out"), inverted.all());
	}

	const testGroup GROUP("unit", {{"grep matches outside one folder", outsideOneFolder},
		{"many grep matches outside", manyOutside}, {"grep matches outside a glob", outsideGlobs},
		{"grep matches in files not included", turnedAwayByInclude}});
}
