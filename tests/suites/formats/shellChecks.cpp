// Which shell scripts bash judges, and that it refuses none it would run.
#include "files.h"
#include "testCase.h"
#include "testEnvironment.h"

namespace {
	struct script {
		std::string name;
		std::string content;
		bool isWritten;
	};

	const std::vector<script> SCRIPTS = {
		{"csh.sh", "#!/bin/csh\nforeach f (a b)\n  echo $f\nend\n", true},
		{"tcsh.sh", "#!/bin/tcsh\nforeach f (a b)\n  echo $f\nend\n", true},
		{"expect.sh", "#!/usr/bin/expect\nif {$a} {\n\tsend (\n}\n", true},
		{"python.sh", "#!/usr/bin/env python3\nprint((1, 2))\n", true},
		{"dash.sh", "#!/bin/dash\nforeach f (a b)\n", false},
		{"env.sh", "#!/usr/bin/env -S bash -e\nforeach f (a b)\n", false},
		{"none.sh", "foreach f (a b)\n", false},
		{"not.sh", "if !( # don't\n\ttrue\n); then\n\techo a\nfi\n", true},
		{"case.sh", "if !(case a in b) true;; esac); then echo; fi\n", true},
		{"extglob.sh", "shopt -s extglob\nls !(a|b)\n", true},
		{"open.sh", "if !( # don't\n\ttrue\n; then\n\techo a\nfi\n", false},
	};

	void judged(testCase& test) {
		for(const script& each : SCRIPTS) {
			const programAnswer written = test.ft({"write", test.pathOf(each.name)}, {.input = each.content});
			test.check(each.name + ": is written only when its own shell takes it", (written.exit == 0) == each.isWritten,
				written.all());
			if(!each.isWritten) {
				test.check(each.name + ": the refusal names the line", text::contains(written.errors, "invalid shell script: ")
					&& text::contains(written.errors, "line "), written.errors);
			}
		}
	}

	void nothingIsRun(testCase& test) {
		test.write("start.sh", "touch '" + test.pathOf("ran") + "'\n");
		testEnvironment::set("BASH_ENV", test.pathOf("start.sh"));
		test.answers("a script is judged", test.ft({"write", test.pathOf("new.sh")}, {.input = "echo 1\n"}), 0, "new.sh");
		test.check("and the file BASH_ENV names is not run", !files::exists(test.pathOf("ran")));
	}

	const testGroup GROUP("formats", {{"shell scripts bash judges", judged}, {"no script is run", nothingIsRun}});
}
