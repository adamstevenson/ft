// What ft secrets takes for a secret, and what it says of files it could not look into.
#include "files.h"
#include "hash.h"
#include "searchChecks.h"
#include "testArchives.h"

#include <unistd.h>

namespace {
	// In parts, so that no scanner of this repository takes them for secrets.
	const std::string KEY = std::string("AKIA") + "QWERTYUIOPASDFGH";
	const std::string VALUE = std::string("Zq8") + "wLm2Rt5x";

	void otherCharsets(testCase& test) {
		test.write("keys/wide.txt", searchChecks::inUtf16("one\nkey " + KEY + "\n"));
		test.write("keys/packed.txt.gz", testArchives::gzip(searchChecks::inBigEndianUtf16("key " + KEY + "\n")));
		test.write("keys/program", std::string("\0\1\2 ", 4) + KEY);
		const programAnswer answer = test.ft({"secrets", "keys"});
		test.answers("keys in UTF-16 text", answer, 0, "keys/wide.txt:2");
		test.answers("keys in compressed UTF-16 text", answer, 0, "keys/packed.txt.gz!packed.txt:1");
		test.answers("binary files are still skipped", answer, 0, "1 binary file skipped");
	}

	void assignments(testCase& test) {
		const std::vector<std::pair<std::string, std::string>> secrets = {
			{"SECRET_KEY = '" + VALUE + "'", "secret key"}, {"PASSWORD_PROD=" + VALUE, "password"},
			{"private_key: " + VALUE, "private key"}, {"AWS_SECRET_ACCESS_KEY=" + VALUE, "access key"},
			{"\"db.password.main\": \"" + VALUE + "\"", "password"},
			{"password = \"two words, " + VALUE + "; `end` it's\"", "password"},
			{"$pwd = 'it\\'s " + VALUE + "';", "password"}, {"password = \"Mastodon2024!x\"", "password"},
			{"password = \"Unsampled-pw7\"", "password"}, {"passwd: \"correct horse #battery\"", "password"},
			{"apiKey=\"" + VALUE + "\", secret='x" + VALUE + "'", "api key"}};
		for(const auto& [line, kind] : secrets) {
			test.write("assigned.txt", line + "\n");
			test.answers("found: " + line, test.ft({"secrets", "assigned.txt"}), 0, " " + kind + " assignment");
		}
	}

	void noSecrets(testCase& test) {
		const Strings lines = {R"(tokenizer = "cl100k_base")", R"(secretary: "Jane-Doe-Smith")", "token_count: 12345678",
			R"(password_file = "Conf-Dir9x")", R"(token_url: "https://login.test/v2")",
			R"("password": "Enter your new password, please!")", "secret: /etc/app/key-2.pem",
			R"(access_key_id = "Key-Name-7")", R"(password = "changeme-123")", R"(api_key = "your_Api_Key_1")",
			R"(password = "<Sample-Password>")", R"(secret = "XXXXXXXX-1")", R"(secret = "Ab1****************")",
			std::string("secret_key = \"wJalrXUtnFEMI/K7MDENG/bPxRfiCY") + "EXAMPLEKEY\""};
		for(const std::string& line : lines) {
			test.write("assigned.txt", line + "\n");
			test.answers("not taken for a secret: " + line, test.ft({"secrets", "assigned.txt"}), 2, "no secrets found");
		}
	}

	void afterLongData(testCase& test) {
		const std::string data = text::part(text::repeat("Ab-secret_9token.xyzKEY0", 40000), 0, 900000);
		test.write("longLine.txt", data + " password=" + VALUE + "\n");
		searchChecks::answersWithin(test, "a password after a long run of data", 3, {"secrets", "longLine.txt"},
			"password assignment");
	}

	// The password holds what the token before it ends in, and is a secret of its own.
	void tokensAssigned(testCase& test) {
		const std::string token = "ghp_" + text::repeat("Ab1", 12);
		test.write("line.txt", "token=" + token + " password=\"b1Ab1Ab1A\"\n");
		const programAnswer answer = test.ft({"secrets", "line.txt"});
		test.answers("a token assigned to a name is one secret", answer, 0, "1 likely secret and 1 possible one in 1 file");
		test.answers("and a password that stands apart is another", answer, 0, "password assignment");
		std::string many;
		for(int number = 0; number < 40000; number++) many += "token=ghp_" + text::format("%036d ", number);
		test.write("many.txt", many);
		searchChecks::answersWithin(test, "many tokens in one line", 10, {"secrets", "many.txt"}, "40000 likely secrets in 1 file");
	}

	void emptySettings(testCase& test) {
		test.write("a/.env", "# nothing set yet\nAPP_NAME=\nDEBUG= \r\nLOG=\n");
		test.answers("empty settings hold no value", test.ft({"secrets", "a"}), 2, "no secrets found in 1 file");
		test.write("a/.env", "A=\n export B = x\nC=\n");
		test.answers("one of three does", test.ft({"secrets", "a"}), 0, " 1 value ");
	}

	void pathsThatMeet(testCase& test) {
		test.write("a/.env", "A=x\n");
		test.makeLink("a", "linked");
		for(const Strings& paths : {Strings{"a", "a/.env"}, {"a/.env", "a/"}, {"linked", "a"}, {"./a/.env", "a/.env"}}) {
			test.answers("a file is counted once: " + text::join(" ", paths), test.ft({"secrets", paths[0], paths[1]}), 0,
				"1 likely secret in 1 file;");
		}
		test.write("two\nlines/x.txt", "key " + KEY + "\n");
		test.answers("a name with a line break keeps to its row", test.ft({"secrets", "two\nlines"}), 0,
			"\ntwo\\nlines/x.txt:1 ");
	}

	void unreadableInAFolder(testCase& test) {
		std::string cut = testArchives::tarBlocks({.name = "b.txt", .content = "key " + KEY + "\n"})
			+ testArchives::tarBlocks({.name = "n", .content = std::string(5000, 'x')});
		cut.resize(cut.size() - 4000);
		test.write("keys/a.txt", "key " + KEY + "\n");
		test.write("keys/cut.tar", cut);
		test.write("keys/cut.zip", "PK\x03\x04 and no more");
		test.write("keys/z.txt", "key " + KEY + "\n");
		const programAnswer answer = test.ft({"secrets", "keys"});
		test.answers("an archive that cannot be read hides no other file", answer, 0, "in 3 files");
		for(const std::string name : {"keys/a.txt:1", "keys/cut.tar!b.txt:1", "keys/z.txt:1"}) {
			test.check("found: " + name, answer.says("\n" + name), answer.all());
		}
		test.check("and is named with the reason", answer.says("could not be read whole: ") && answer.says("keys/cut.tar ends in ")
			&& answer.says("keys/cut.zip"), answer.all());
		test.answers("given by itself it fails", test.ft({"secrets", "keys/cut.tar"}), 1, "");
		test.write("clean/cut.zip", "PK\x03\x04 and no more");
		test.answers("no secrets is not all there is to say", test.ft({"secrets", "clean"}), 2,
			"no secrets found in 0 files; could not be read whole: ");

		test.write("mixed/locked.txt", "a\n");
		test.write("mixed/open.txt", "key " + KEY + "\n");
		test.makeFolder("mixed/closed", 0);
		files::setMode("mixed/locked.txt", 0);
		const programAnswer mixed = test.ft({"secrets", "mixed"});
		files::setMode("mixed/closed", 0700);
		test.answers("nor does a file or a folder nobody may read", mixed, 0, "mixed/open.txt:1");
		if(::geteuid() == 0) return;
		for(const std::string name : {"cannot read mixed/locked.txt: Permission denied", "cannot read the folder mixed/closed: "}) {
			test.check("told: " + name, mixed.says(name), mixed.all());
		}
	}

	void notLookedInto(testCase& test) {
		std::string noise;
		for(int number = 0; number < 3000; number++) noise += hash::ofText(std::to_string(number), "md5");
		testArchives::writeZip(test.pathOf("damaged.zip"),
			{{.name = "notes.txt", .content = noise + " password=" + VALUE + "\n"}});
		std::string packed = test.read("damaged.zip");
		packed.replace(20000, 40, std::string(40, '\xFF'));
		test.write("damaged.zip", packed);
		test.answers("a member that does not unpack is no member without secrets", test.ft({"secrets", "damaged.zip"}), 1,
			"notes.txt in the zip does not decompress");

		test.write("locked.txt", "a\n");
		files::setMode("locked.txt", 0);
		test.same("why a file cannot be read", text::trim(test.ft({"secrets", "locked.txt"}).all()),
			"ft: cannot read locked.txt: Permission denied");
	}

	const testGroup GROUP("search", {{"secrets in UTF-16 and compressed text", otherCharsets},
		{"secrets assigned", assignments}, {"lines that hold no secret", noSecrets},
		{"tokens that are assigned", tokensAssigned}, {"empty settings", emptySettings},
		{"paths that lead to one secret", pathsThatMeet}, {"secrets beside what cannot be read", unreadableInAFolder},
		{"a secret after long data", afterLongData}, {"secrets where nothing can be read", notLookedInto}});
}
