// ft index of a folder and ft outline of a file: the declarations and where they are.
#include "answerWords.h"
#include "testCase.h"

namespace {
	using namespace answerWords;

	void codeFiles(testCase& test) {
		test.write("tree/a.php", "<?php\nclass Alpha {\n\tfunction beta() {\n\t}\n}\n");
		test.write("tree/sub/c.py", "def gamma():\n    pass\n");
		test.write("tree/readme.txt", "not code\n");
		test.write("tree/vendor/skip.php", "<?php\nclass ShouldSkip {\n}\n");
		const programAnswer answer = test.ft({"index", "tree"});
		test.check("index finds declarations across files", answer.exit == 0
			&& hasAll(answer.output, {"a.php:2: class Alpha", "sub/c.py:1: def gamma"}), answer.all());
		test.check("index skips vendored dirs", !answer.says("ShouldSkip"), answer.output);
		test.check("index ignores non-code files", !answer.says("readme"), answer.output);
		const programAnswer file = test.ft({"index", "tree/a.php"});
		test.check("index errors on a non-directory", file.exit == 1 && file.complains("not a directory"), file.all());
		const programAnswer help = test.ft({"help", "index"});
		test.check("index is documented in help", help.exit == 0 && hasInAnyCase(help.output, "declaration"), help.all());
	}

	// Told by their first line.
	void scripts(testCase& test) {
		test.write("tree/tool", "#!/usr/bin/env php\n<?php\nclass ToolBox {\n\tconst LIMIT = 5;\n"
			"\tpublic static function go() {\n\t}\n}\n");
		test.write("tree/build", "#!/usr/bin/env bash\nfunction build() {\n\techo hi\n}\n");
		test.write("tree/report", "#!/usr/bin/awk -f\nfunction report() {\n\tprint\n}\n");
		const programAnswer index = test.ft({"index", "tree"});
		test.check("index reads an extensionless PHP script by its shebang", hasAll(index.output,
			{"tool:3: class ToolBox", "tool:5: public static function go", "tool:4: const LIMIT"}), index.all());
		test.check("index reads an extensionless shell script by its shebang", index.says("build:2: function build()"),
			index.all());
		test.check("index skips an extensionless script of a language it does not know", !index.says("report"), index.all());
		const programAnswer outline = test.ft({"outline", "tree/tool"});
		test.check("outline reads an extensionless PHP script as PHP",
			hasAll(outline.output, {"class ToolBox", "public static function go", "const LIMIT"}), outline.all());
	}

	void outlines(testCase& test) {
		test.write("outline.php", "<?php\n\nclass Cart\n{\n\tprivate $items = array();\n\n"
			"\tpublic function addItem($sku)\n\t{\n\t\t$this->items[] = $sku;\n\t}\n}\n");
		const programAnswer code = test.ft({"outline", "outline.php"});
		test.check("outline lists declarations with line numbers",
			hasAll(code.output, {"3:", "class Cart", "7:", "function addItem"}), code.all());
		test.check("outline omits plain body lines", !code.says("items[] ="), code.output);
		test.write("outline.md", "# Title\n\nbody text\n\n## Section\n\nmore\n");
		const programAnswer prose = test.ft({"outline", "outline.md"});
		test.check("outline lists markdown headings", hasAll(prose.output, {"1:", "# Title", "5:", "## Section"})
			&& !prose.says("body text"), prose.all());
	}

	const testGroup GROUP("unit", {{"index", codeFiles}, {"index of scripts without an extension", scripts},
		{"outline", outlines}});
}
