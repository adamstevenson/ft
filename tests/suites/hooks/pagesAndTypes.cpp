// ft-hook's cleanCodeLint on what reads like broken style and is none: the page around code, the types of TypeScript
// and an if whose else comes a line later.
#include "hookChecks.h"

namespace {
	struct styleCase {
		std::string name;
		std::string content;
		// The rules it breaks: "hard ternary, soft leftover".
		std::string rules;
	};

	// Each file is there when it is judged, as after an edit.
	void checkRules(testCase& test, const std::vector<styleCase>& cases) {
		const hookChecks checks(test, {builtPrograms::path("ft-hook")});
		int number = 0;
		for(const auto& [name, content, rules] : cases) {
			const std::string session = "case-" + std::to_string(++number);
			test.write("project/" + name, content);
			const std::string path = checks.projectFolder() + "/" + name;
			checks.answerTo({"cleanCodeLint"},
				checks.projectEdit(Json::object({{path, hookChecks::replacing("x", content)}}), session));
			Strings broken;
			const Json state = checks.lintState(session);
			for(const Json& found : state["violations"][path].items()) {
				broken.push_back(found["severity"].text() + " " + found["rule"].text());
			}
			test.same(name + " " + Json(content).plain(), text::join(", ", broken), rules);
		}
	}

	void pagesOfPhp(testCase& test) {
		checkRules(test, {
			{"a.php", "<?php\nf();\n?>\n<p>Need help ? Call us: now</p>\n", ""},
			{"a.php", "<p>Need help ? Call us: now</p>\n", ""},
			{"a.php", "<p>Need help ? Call <?= $name ?> now: 5</p>\n", ""},
			{"a.php", "<p>Need help ?</p> <?php $a = $b > 1 ? c : d; ?> <p>\n", "hard ternary"},
			{"a.php", "<p>Don't</p>\n<?php\n$a = '?>'; $b = $c ? d : e;\n", "soft ternary"},
			{"a.php", "<p>Don't</p>\n<?php\n$t = '\n?>\n';\n$a = $b ? c : d;\n", "hard ternary"},
			{"a.php", "<p>Don't</p>\n<?php\n$a = $b ? c : d;\n", "hard ternary"},
			{"a.php", "<?php f(); ?>\n<script\n\tdefer>\n\tlet a = b ? c : d;\n</script>\n<p>So ? Yes: so</p>\n",
				"hard ternary"},
			{"a.php", "<script>\n\tlet n = <?= $n ?>;\n\tlet a = b ? c : d;\n</script>\n", "hard ternary"},
			{"a.php", "<?php\nf();\n?>\n    <p>Indented</p>\n", "hard tabs"},
		});
	}

	void componentsOfVue(testCase& test) {
		checkRules(test, {
			{"a.vue", "<template>\n\t<p>Quelle heure est-il ? Il est 10:30</p>\n</template>\n", ""},
			{"a.vue", "<template>\n\t<p>So ? Yes: so</p>\n</template>\n<script>\nlet a = b ? c : d;\n</script>\n",
				"hard ternary"},
			{"a.vue", "<script setup lang=\"ts\">\ntype A<T> = T extends B ? C : D;\n</script>\n", "soft ternary"},
		});
	}

	void typesOfTypeScript(testCase& test) {
		checkRules(test, {
			{"t.ts", "type Unwrapped<T> = T extends Promise<infer U> ? U : T;\n", "soft ternary"},
			{"t.ts", "type A<T> = T extends B\n\t? { kind: T }\n\t: never;\n", "soft ternary"},
			{"t.ts", "let a = b ? c : d;\n", "hard ternary"},
			{"t.ts", "let a = b\n\t? { kind: c }\n\t: d;\n", "hard ternary"},
			{"t.js", "let a = b.extends ? c : d;\n", "hard ternary"},
		});
		const hookChecks checks(test, {builtPrograms::path("ft-hook")});
		test.write("project/part.ts", "type A<T> = T extends B\n\t? { kind: T }\n\t: never;\n");
		const std::string path = checks.projectFolder() + "/part.ts";
		checks.answerTo({"cleanCodeLint"},
			checks.projectEdit(Json::object({{path, hookChecks::replacing("x", "\t? { kind: T }")}}), "part"));
		test.same("the second line of a type, written alone, holds nothing",
			checks.lintState("part")["violations"][path].at(0)["severity"].text(), "soft");
	}

	void anElseOnTheNextLine(testCase& test) {
		checkRules(test, {
			{"e.php", "<?php\nif($x) { a(); }\nelse { b(); }\n", ""},
			{"e.php", "<?php\nif($x) { a(); }\n\nelseif($y) { b(); }\nelse { c(); }\n", ""},
			{"e.js", "if(x) { a(); }\nelse if(y) { b(); }\n", ""},
			{"e.js", "if(x) { a(); }\nelsewhere();\n", "hard one-line-if"},
			{"e.php", "<?php\nif($x) { a(); }\nb();\n", "hard one-line-if"},
		});
	}

	// Pages with openings that nothing closes, for which a careless pattern reads to the end each time.
	void longPages(testCase& test) {
		const hookChecks checks(test, {builtPrograms::path("ft-hook")});
		for(const std::string piece : {"<script ", "?>", "<?", "<?php '", "<?php\n<<<A\n", "? > : "}) {
			test.write("project/long.php", text::repeat(piece, 60000));
			const Json input = Json::object({{checks.projectFolder() + "/long.php",
				hookChecks::replacing("x", "$a = 1;")}});
			checks.soonAnswerTo("a file full of " + piece, {"cleanCodeLint"}, checks.projectEdit(input, "long"));
		}
	}

	const testGroup GROUP("hooks", {{"pages of PHP", pagesOfPhp}, {"long pages", longPages},
		{"components of Vue", componentsOfVue}, {"types of TypeScript", typesOfTypeScript}, {"an else on the next line", anElseOnTheNextLine}});
}
