// Which settings, URLs and tokens ft secrets reports, and which values ft env keeps to itself.
#include "searchChecks.h"
#include "secretMask.h"

namespace {
	// In parts, so that no scanner of this repository takes them for secrets.
	const std::string VALUE = std::string("Zq8") + "wLm2Rt5x";

	void isFound(testCase& test, const std::string& line, const std::string& words) {
		test.write("line.txt", line + "\n");
		test.answers("found: " + line, test.ft({"secrets", "line.txt"}), 0, words);
	}

	void areNoSecrets(testCase& test, const Strings& lines) {
		for(const std::string& line : lines) {
			test.write("line.txt", line + "\n");
			test.answers("not taken for a secret: " + line, test.ft({"secrets", "line.txt"}), 2, "no secrets found");
		}
	}

	void passAsAWord(testCase& test) {
		for(const std::string name : {"DB_PASS", "SMTP_PASS", "PASS", "pass", "dbPass", "DBPass", "dbPASS", "PASSPHRASE",
			"key_passphrase", "secret_pass"}) {
			isFound(test, name + "=" + VALUE, "password assignment  Zq8w… (11 chars)");
		}
		isFound(test, "'pass' => '" + VALUE + "',", "password assignment");
		areNoSecrets(test, {"bypass=" + VALUE, "compass: " + VALUE, "BYPASS=" + VALUE, "Compass=" + VALUE,
			"pass_rate: " + VALUE, "pass-through: " + VALUE, "passed=" + VALUE, "DB_PASS=$DB_PASSWORD_1"});
	}

	void urlPasswords(testCase& test) {
		isFound(test, "postgres://app:S3cret@db", "password in a URL    postgres://… (6 chars)");
		isFound(test, "DATABASE_URL=\"mongodb+srv://app:p%40ss/w0rd@db/x\"", "mongodb+srv://… (11 chars)");
		isFound(test, "redis://:hunter2@localhost:6379/0", "redis://… (7 chars)");
		isFound(test, "redis://:h\xC3\xBCnter2@localhost", "redis://… (7 chars)");
		isFound(test, "[\"http://localhost:8080\",\"postgres://app:S3cret@db\"]", "postgres://… (6 chars)");
		isFound(test, "http://localhost:8080,postgres://app:S3cret@db", "postgres://… (6 chars)");
		isFound(test, "secret=\"postgres://app:S3cretPass@db\"", "1 possible secret in 1 file");
		isFound(test, "https://x:ghp_" + text::repeat("Ab1", 12) + "@github.com", "1 likely secret in 1 file");
		areNoSecrets(test, {"postgres://user:password@host/db", "postgres://user:PASS@host", "https://u:<password>@host",
			"mysql://user:your_password@host", "mysql://root:changeme@host", "https://user:****@host", "https://user:xxx@host",
			"postgres://$user:$pass@host", "postgres://u:${DB_KEEPER:-Abc1}@host", "postgres://{user}:{password}@{host}",
			"postgres://%s:%s@%s/%s", "postgres://u:%DB_PASS%@host", "https://host:8080/@scope/name",
			"http://localhost:3000?to=a@b.c", "https://user@host/a:b", "ssh://git@host:2222/x", "redis://:@localhost"});
	}

	void accountKeys(testCase& test) {
		isFound(test, "AccountName=x;AccountKey=" + VALUE + "/" + VALUE + "==;EndpointSuffix=core",
			"account key assignment Zq8w… (25 chars)");
		isFound(test, "AZURE_ACCOUNT_KEY=" + VALUE, "account key assignment");
	}

	void definedConstants(testCase& test) {
		isFound(test, "define('DB_PASSWORD', '" + VALUE + "');", "password assignment  Zq8w… (11 chars)");
		isFound(test, "define( \"AUTH_KEY\", \"" + VALUE + "\" );", "auth key assignment");
		areNoSecrets(test, {"define('DB_PASSWORD', DB_PASSWORD_2);", "define('DB_PASSWORD', 'password_here');",
			"define('DB_NAME', '" + VALUE + "');", "call('password', '" + VALUE + "');",
			"define('PASSWORD_FILE', '" + VALUE + "');"});
	}

	void typesAndPrefixes(testCase& test) {
		const Strings lines = {"const API_KEY: &str = \"" + VALUE + "\";", "const API_KEY: &'static str = \"" + VALUE + "\";",
			"password: string = \"" + VALUE + "\"", "token: Optional[str] = '" + VALUE + "'",
			"let secret: string | null = '" + VALUE + "';", "password = b'" + VALUE + "'", "password: bytes = rb\"" + VALUE + "\""};
		for(const std::string& line : lines) isFound(test, line, "Zq8w… (11 chars)");
		isFound(test, "token: " + VALUE + " user=\"some-body-else\"", "token assignment     Zq8w… (11 chars)");
		areNoSecrets(test, {"password: string = readPassword9()", "password: string;", "token = f\"user-{name}-9\"",
			"password: string == \"" + VALUE + "\""});
	}

	void signsInQuotes(testCase& test) {
		for(const std::string value : {"S3cret(pw9", "(S3cretpw9", "@S3cretpw9", "&S3cretpw9", "*S3cretpw9", "%S3cretpw9"}) {
			isFound(test, "password = \"" + value + "\"", "password assignment  " + value.substr(0, 4) + "… (10 chars)");
			areNoSecrets(test, {"password = " + value});
		}
		areNoSecrets(test, {"password = \"$S3cretpw9\"", "password = \"{S3cretpw9}\"", "password = \"<S3cretpw9>\"",
			"password: '%env(DB_PASSWORD_1)%'", "password = \"%DB_PASS_1%\"", "password = \"%(db_pass_1)s\"",
			"password = \"@db.pass-1@\""});
	}

	void examples(testCase& test) {
		areNoSecrets(test, {std::string("key AKIA") + "IOSFODNN7EXAMPLE", std::string("access_key = \"AKIA") + "IOSFODNN7EXAMPLE\"",
			std::string("export AWS_ACCESS_KEY_ID=AKIA") + "IOSFODNN7EXAMPLE", "key AKIA" + text::repeat("X", 16), "ghp_" + text::repeat("x", 36), "github_pat_" + text::repeat("x", 30),
			"sk_live_" + text::repeat("x", 24), "xoxb-" + text::repeat("xxxx-", 4) + "x",
			"sk-ant-api03-" + text::repeat("x", 30), "AIza" + text::repeat("x", 35),
			"https://hooks.slack.com/services/T00000000/B00000000/" + text::repeat("X", 24)});
		isFound(test, "ghp_" + text::repeat("x", 35) + "1", "GitHub token");
		isFound(test, std::string("AKIA") + "IOSFODNNEXAMPLE7", "AWS access key");
		isFound(test, std::string("AWS_KEY=AKIA") + "IOSFODNN7EXAMPLE", "1 likely secret in 1 file");
	}

	void emptyCredentials(testCase& test) {
		for(const std::string content : {"", " \r\n\n"}) {
			test.write("a/.netrc", content);
			test.answers("an empty credentials file holds nothing", test.ft({"secrets", "a"}), 2, "no secrets found in 1 file");
		}
		test.write("a/.netrc", "machine x\n");
		test.answers("one with a line does", test.ft({"secrets", "a"}), 0, "credentials file");
	}

	void charactersCounted(testCase& test) {
		isFound(test, "password=\"S\xC3\xA4\xC3\xB6\xC3\xBC-1234\"", "Sä… (9 chars)");
		test.same("in a masked value", secretMask::shown("DB_PASSWORD", "S\xC3\xA4\xC3\xB6\xC3\xBC-1234"), "[masked, 9 chars]");
	}

	void longLines(testCase& test) {
		const std::vector<std::pair<std::string, std::string>> lines = {{"starts of URLs", "://a:"}, {"ports", "http://h:8080;"},
			{"letters and digits", "a1"}, {"names of passwords", "dbPass:"}, {"typed names", "token: &str<a "},
			{"definitions", "define('a_"}, {"prefixed values", "token=f'a "},
			{"keys of examples", std::string("AKIA") + "IOSFODNN7EXAMPLE."}};
		for(const auto& [label, piece] : lines) {
			test.write("long.txt", text::repeat(piece, 3000000 / piece.size()) + " db_pass=" + VALUE + " u://a:S3cret@h\n");
			searchChecks::answersWithin(test, "a long line of " + label, 10, {"secrets", "long.txt"}, "u://… (6 chars)");
		}
	}

	void maskedSettings(testCase& test) {
		const Strings values = {"a=1;secret_key=x1", "secret-key=x1", "access_key=x1", "private_key=x1", "--api-key=x1",
			"u?api_key=x1", "account_key=x1", "Authorization: Bearer x1", "Authorization: Basic x1", "-H 'Authorization: Bearer x1'",
			"authorization=x1", "credentials=x1", "user: a, password: x1", "{password: x1}", "passphrase=x1",
			R"({"private-key":"x1"})", "Bearer abc123x1", "Basic dXNlcjpwYXNz"};
		for(const std::string& value : values) {
			test.same("masked: " + value, secretMask::shown("OPTIONS", value),
				"[masked, " + std::to_string(value.size()) + " chars, holds a password or key]");
		}
		for(const std::string value : {"token_count=5", "password_file=/x", "password_file: /x", "secret_key_id=5", "password:x",
			"password: ", "Basic settings", "Visual Basic 2019.1", "Bearer of news", "monkey=5"}) {
			test.same("shown: " + value, secretMask::shown("OPTIONS", value), value);
		}
	}

	void references(testCase& test) {
		test.same("a password that starts with a dollar", secretMask::shown("PASSWORD", "$uperSecret1"), "[masked, 12 chars]");
		for(const std::string value : {"$DB_PASS_2", "${dbPass}", "{{ db_pass }}", "vault://path"}) {
			test.same("a reference: " + value, secretMask::shown("PASSWORD", value), "[reference: " + value + "]");
		}
		test.same("a URL in a value", secretMask::shown("DSN", "see postgres://u:hunter2/pw@h/d"),
			"[masked, 31 chars, a URL with a password (postgres://)]");
	}

	const testGroup GROUP("search", {{"pass as a word of a name", passAsAWord}, {"passwords in URLs", urlPasswords},
		{"account keys", accountKeys}, {"defined constants", definedConstants}, {"types and prefixes", typesAndPrefixes},
		{"signs in quoted passwords", signsInQuotes}, {"keys of examples", examples},
		{"empty credentials files", emptyCredentials}, {"characters of a secret", charactersCounted},
		{"secrets after long lines", longLines}, {"settings in a masked value", maskedSettings},
		{"references to a secret", references}});
}
