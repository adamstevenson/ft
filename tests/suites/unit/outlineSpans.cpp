// Where each declaration's body ends in ft outline, so that top-level code after it is not read as its length.
#include "testCase.h"

namespace {
	void phpBodies(testCase& test) {
		test.write("m.php", "<?php\nconst LIMIT = 3;\nfunction load(\n\t$path\n) {\n\treturn 1;\n}\n\necho load(1);\n"
			"echo load(2);\n\ninterface Runs\n{\n\tpublic function run();\n}\n");
		const programAnswer run = test.ft({"outline", "m.php"});
		test.check("outline gives a function its lines, and none to a constant or an abstract method", run.exit == 0
			&& run.says("    3: function load($path) {  (lines 3-7)\n") && run.says("    2: const LIMIT = 3;\n")
			&& run.says("   12: interface Runs  (lines 12-15)\n") && run.says("   14: \tpublic function run();\n"), run.all());
	}

	void pythonBlocks(testCase& test) {
		test.write("m.py", "def a(x):\n    return x\n\nprint(1)\n\nclass B:\n    def m(self) -> int:\n        return 1\n");
		const programAnswer run = test.ft({"outline", "m.py"});
		test.check("outline spans Python blocks by their indentation", run.exit == 0
			&& run.says("    1: def a(x):  (lines 1-2)\n") && run.says("    6: class B:  (lines 6-8)\n"), run.all());
	}

	const testGroup GROUP("unit", {{"outline spans of PHP", phpBodies}, {"outline spans of Python", pythonBlocks}});
}
