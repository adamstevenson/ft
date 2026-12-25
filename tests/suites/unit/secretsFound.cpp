// ft secrets: what it takes for a secret, masked, and what it leaves alone.
#include "folderCalls.h"
#include "regex.h"
#include "testArchives.h"
#include "testCase.h"

namespace {
	// Put together here, so that no search of this repository for secrets finds one.
	const std::string GITHUB_TOKEN = "ghp_" + text::repeat("A1b2", 9);
	const std::string ANTHROPIC_KEY = "sk-ant-api03-" + text::repeat("Zq9x", 10);
	const std::string AWS_KEY = std::string("AKIA") + "ABCDEFGHIJKLMNOP";
	const std::string RSA = "RSA PRIVATE KEY-----";

	void writeAppScript(testCase& test) {
		test.write("app.js", "const t = '" + GITHUB_TOKEN + "';\nconst k = \"" + ANTHROPIC_KEY + "\";\n");
	}

	void writePlaceholders(testCase& test) {
		test.write("placeholder.php", "<?php\n$password = 'changeme';\n$token = getenv('TOKEN');\n$secret = '${SECRET}';\n"
			"$password = $_POST['password'];\n");
	}

	void writeProject(testCase& test) {
		writeAppScript(test);
		writePlaceholders(test);
		test.write("config.php", "<?php\n$password = 'hunter2Secret!';\n$db = 'x';\n");
		test.write("keys/id_rsa", "-----BEGIN " + RSA + "\nMIIEabc\n-----END " + RSA + "\n");
		test.write(".env", "API_TOKEN=abcd1234efgh5678\nDEBUG=true\n");
		test.write(".git/config", "token = " + GITHUB_TOKEN + "\n");
		test.write("blob.bin", std::string(2, '\0') + GITHUB_TOKEN);
		test.write("tests/fixtures/fake.txt", "aws = " + AWS_KEY + "\n");
	}

	void projectScan(testCase& test) {
		writeProject(test);
		const programAnswer run = folderCalls::ft(test, {"secrets", test.folder()});
		const std::string& out = run.output;
		test.check("secrets gives a verdict sentence first", run.exit == 0
			&& regex::matches(R"(~^\d+ likely secrets and \d+ possible ones? in 5 files; do not share them~)", out), run.all());
		test.check("secrets finds a private key", regex::matches(R"(~^keys/id_rsa:1\s+private key~m)", out), out);
		test.check("secrets finds a GitHub token, masked",
			regex::matches(R"(~^app\.js:1\s+GitHub token\s+ghp_… \(40 chars\)~m)", out), out);
		test.check("secrets finds an Anthropic key", regex::matches(R"(~^app\.js:2\s+Anthropic key~m)", out), out);
		test.check("secrets finds a password assignment as possible",
			regex::matches(R"(~^config\.php:2\s+password assignment\s+hunt… \(14 chars\)\s+possible~m)", out), out);
		test.check("secrets flags a .env file and its token", regex::matches(R"(~^\.env:1\s+\.env file~m)", out)
			&& regex::matches(R"(~^\.env:1\s+token assignment~m)", out), out);
		test.check("secrets finds an AWS key",
			regex::matches(R"(~^tests/fixtures/fake\.txt:1\s+AWS access key~m)", out), out);
		test.check("secrets leaves placeholders, references and .git alone",
			!run.says("placeholder.php") && !run.says(".git/"), out);
		test.check("secrets skips binary files and says so", !run.says("blob.bin") && run.says("1 binary file skipped"), out);
		test.check("secrets never prints a whole secret", !run.says(GITHUB_TOKEN) && !run.says(ANTHROPIC_KEY)
			&& !run.says("hunter2Secret!") && !run.says(AWS_KEY) && !run.says("abcd1234efgh5678"), out);
		const programAnswer allowed = folderCalls::ft(test, {"secrets", "--allow", "tests/fixtures/*", test.folder()});
		test.check("secrets allow skips matching paths",
			allowed.exit == 0 && !allowed.says("fake.txt") && allowed.says("app.js"), allowed.all());
	}

	void singleFiles(testCase& test) {
		writePlaceholders(test);
		const programAnswer none = test.ft({"secrets", "placeholder.php"});
		test.check("secrets with nothing found exits 2 and says so",
			none.exit == 2 && text::startsWith(none.output, "no secrets found in 1 file"), none.all());
		testArchives::writeZip("bundle.zip",
			{{.name = "deploy/.env", .content = "STRIPE_KEY=sk_live_" + text::repeat("9aB", 8) + "\n"}});
		const programAnswer packed = test.ft({"secrets", "bundle.zip"});
		test.check("secrets looks inside an archive",
			packed.exit == 0 && regex::matches(R"(~^bundle\.zip!deploy/\.env:1\s+Stripe secret key~m)", packed.output),
			packed.all());

		writeAppScript(test);
		const programAnswer recorded = folderCalls::ft(test, {"--records", "secrets", test.pathOf("app.js")});
		const Json record = recorded.json();
		const std::string data = record["data"].text();
		test.check("secrets --records hands on location TAB kind rows, masked, no verdict",
			text::startsWith(data, "app.js:1\tGitHub token\t") && !text::contains(data, "do not share")
			&& !text::contains(data, GITHUB_TOKEN) && record["files"] == Json(Strings{test.pathOf("app.js")}), recorded.output);
	}

	const testGroup GROUP("unit", {{"secrets of a project", projectScan}, {"secrets of single files", singleFiles}});
}
