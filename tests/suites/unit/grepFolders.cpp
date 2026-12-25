// ft grep, ls, tally and stats given folders and globs, names with brackets among them.
#include "answerWords.h"
#include "batchPayload.h"
#include "regex.h"
#include "testCase.h"

namespace {
	using namespace answerWords;

	void writeTree(testCase& test) {
		test.write("tree/top.php", "needle at top\n");
		test.write("tree/sub/deep.js", "buried needle\n");
		test.write("tree/.git/config", "needle in git\n");
		test.write("tree/.claude/worktrees/wt/copy.php", "needle in a worktree copy\n");
		test.write("tree/blob.bin", std::string("x\0needle\0y\n", 11));
	}

	void walks(testCase& test) {
		writeTree(test);
		const programAnswer all = test.ft({"grep", "-r", "needle", "tree"});
		test.check("grep -r walks nested directories",
			hasAll(all.output, {"top.php:1:needle at top", "deep.js:1:buried needle"}), all.all());
		test.check("grep -r skips .git and binary files", hasNone(all.output, {".git", "blob.bin"}), all.output);
		test.check("grep -r skips .claude (worktree copies of the repo)", hasNone(all.output, {".claude", "copy.php"}),
			all.output);
		const programAnswer unasked = test.ft({"grep", "needle", "tree"});
		test.check("grep of a directory without -r searches it, saying so", unasked.exit == 0 && unasked.says("deep.js:")
			&& text::contains(unasked.all(), "searched every file below "), unasked.all());
	}

	void chosenNames(testCase& test) {
		writeTree(test);
		const programAnswer included = test.ft({"grep", "-r", "--include", "*.php", "needle", "tree"});
		test.check("grep -r --include filters by glob, naming the file it left out",
			hasAll(included.output, {"top.php", "include=\"*.php\" left out", "deep.js:1; add *.js to include"})
			&& !included.says("deep.js:1:buried needle"), included.all());
		const programAnswer pruned = test.ft({"grep", "-r", "--exclude", "sub,*.php", "needle", "tree"});
		test.check("grep -r --exclude prunes matching directories and files", pruned.exit == 2 && !pruned.says("needle"),
			pruned.all());
		const programAnswer rest = test.ft({"grep", "-r", "--exclude", "sub", "needle", "tree"});
		test.check("grep -r --exclude of a directory keeps the rest", rest.says("top.php") && !rest.says("deep.js"),
			rest.all());

		test.write("tree/other.php", "needle in other\n");
		const programAnswer globbed = test.ft({"grep", "needle", "tree/*.php"});
		test.check("grep expands a glob path to the files it names", hasAll(globbed.output, {"top.php:1:", "other.php:1:"})
			&& !globbed.says("deep.js"), globbed.all());
		const programAnswer dropped = test.ft({"grep", "--exclude", "other*", "needle", "tree/*.php"});
		test.check("grep --exclude drops a file a glob found, without -r", hasAll(dropped.output, {"top.php", "\n1:"})
			&& !dropped.says("other.php"), dropped.all());
		const programAnswer none = test.ft({"grep", "needle", "tree/*.none"});
		test.check("grep names a glob that matches no file", none.exit == 1 && none.complains("*.none"), none.all());
	}

	void digitsInOrder(testCase& test) {
		for(const std::string name : {"10", "9", "1e1", "010"}) test.write("deep/" + name, "named " + name + "\n");
		const programAnswer answer = test.ft({"grep", "named", "**"}, {.folder = test.pathOf("deep")});
		Strings ordered;
		for(const regex::match& match : regex::all("~named (\\w+)$~m", answer.output)) ordered.push_back(match[1]);
		test.check("a ** glob gives names made of digits in byte order", ordered == Strings{"010", "10", "1e1", "9"},
			answer.all());
	}

	// Brackets are glob syntax and characters of real names, as in the routes of Next.js. pages/i/ is a decoy that [id]
	// would match as a class of characters.
	void writeRoutes(testCase& test) {
		test.write("app[id].tsx", "export function AppPage() {\n\treturn 'app page';\n}\n");
		test.write("pages/[id]/index.tsx", "export interface IdProps {\n\tid: string;\n}\n\n"
			"export default function IdPage() {\n\treturn 'id page';\n}\n");
		test.write("pages/[...slug].tsx", "export const SlugPage = () => 'slug page';\n");
		test.write("pages/i/index.tsx", "export function DecoyPage() {\n\treturn 'decoy page';\n}\n");
	}

	void bracketNames(testCase& test) {
		writeRoutes(test);
		test.write("a.c", "int a;\n");
		test.write("b.h", "int b;\n");
		const programAnswer found = test.ft({"grep", "page", "pages/[id]/*.tsx"});
		test.check("a glob through a [id] folder searches that folder, not one the brackets would match as a class",
			hasAll(found.output, {"pages/[id]/index.tsx", "\n6:"}) && !found.says("decoy"), found.all());
		const programAnswer glob = test.ft({"grep", "int", "*.[ch]"});
		test.check("brackets that name no real file still work as a glob class",
			hasAll(glob.output, {"\na.c:1:", "\nb.h:1:"}), glob.all());
		const programAnswer listed = test.ft({"ls", "pages/[id]/*"});
		test.check("ls through a [id] folder lists that folder",
			listed.says("pages/[id]/index.tsx") && !listed.says("pages/i/"), listed.all());
		const programAnswer counted = test.ft({"tally", "--pattern", "'(.+)'", "pages/[id]/*.tsx"});
		test.check("tally through a [id] folder reads that folder", regex::matches("~^\\s+1  id page$~m", counted.output),
			counted.all());
		const programAnswer named = test.ft({"grep", "page", "app[id].tsx", "pages/[...slug].tsx"});
		test.check("a file named with brackets is read as named",
			hasAll(named.output, {"app[id].tsx:2:", "pages/[...slug].tsx:1:"}), named.all());
	}

	void bracketNamesInOtherTools(testCase& test) {
		writeRoutes(test);
		const std::string page = "pages/[id]/index.tsx";
		const programAnswer edited = test.ft({"batch", page},
			{.input = batchPayload::replacing("in " + page, "\treturn 'id page';", "\treturn 'id page edited';")
				+ batchPayload::END});
		test.check("batch edits a file whose path has brackets", edited.exit == 0
			&& text::contains(test.read(page), "id page edited"), edited.all());
		const programAnswer outline = test.ft({"outline", page});
		test.check("outline reads tsx: an interface and a default export",
			hasAll(outline.output, {"export interface IdProps", "export default function IdPage"}), outline.all());
		const programAnswer arrow = test.ft({"outline", "pages/[...slug].tsx"});
		test.check("outline reads a tsx arrow-function export", arrow.says("export const SlugPage"), arrow.all());
		const programAnswer declared = test.ft({"def", "IdPage", page});
		test.check("def reads a tsx declaration as a brace block", declared.says("return 'id page edited';")
			&& !declared.says("no block syntax"), declared.all());
		const programAnswer index = test.ft({"index", "."});
		test.check("index covers tsx files", hasAll(index.output, {"IdPage", "SlugPage"}), index.all());
	}

	void countsInFolders(testCase& test) {
		writeRoutes(test);
		const programAnswer below = test.ft({"tally", "--pattern", "page", "pages"});
		test.check("tally of a folder counts in the files below it", below.exit == 0 && below.says("  page"), below.all());
		test.makeFolder("bare");
		const programAnswer bare = test.ft({"stats", "bare"});
		test.check("stats refuses a folder without a text file instead of counting it as an empty file", bare.exit == 1
			&& bare.complains("holds no text file"), bare.all());

		test.write("globbed/one.log", "ERROR [E1]\nWARN [E2]\n");
		test.write("globbed/two.log", "ERROR [E1]\nERROR [E3]\n");
		test.write("globbed/skip.txt", "ERROR [E9]\n");
		const programAnswer tallied = test.ft({"tally", "--pattern", "ERROR \\[(E\\d)\\]", "globbed/*.log"});
		test.check("tally expands a glob into the files it names, as grep and ls do", tallied.exit == 0
			&& regex::matches("~^\\s+2  E1$~m", tallied.output) && !tallied.says("E9"), tallied.all());
		const programAnswer summed = test.ft({"stats", "--pattern", "E(\\d)", "globbed/*.log"});
		test.check("stats expands a glob into the files it names", regex::matches("~^sum\\s+7$~m", summed.output),
			summed.all());
		const programAnswer none = test.ft({"tally", "globbed/*.csv"});
		test.check("tally names a glob that matches no file", none.exit == 1 && none.complains("no file matches"),
			none.all());
	}

	const testGroup GROUP("unit", {{"grep below a folder", walks}, {"grep of names chosen by a glob", chosenNames},
		{"a glob gives digits in byte order", digitsInOrder}, {"names with brackets", bracketNames},
		{"names with brackets in batch, outline, def and index", bracketNamesInOtherTools},
		{"tally and stats of folders and globs", countsInFolders}});
}
