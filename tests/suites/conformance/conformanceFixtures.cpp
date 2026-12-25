#include "conformanceFixtures.h"

#include "testArchives.h"
#include "testCertificates.h"

#include <unistd.h>

namespace {
	// The word the examples look for the sleeping program by.
	const std::string SLEEPER = "ft-conformance-sleeper";
	const std::string PAGE = "<html><head><title>ft</title></head><body>hello</body></html>\n";

	const std::map<std::string, std::string> FILES = {
		{"notes.txt", "alpha 1\nbeta 22\ngamma 333\nalpha 4\n"},
		{"code.php", "<?php\nclass Cart {\n    function total() {\n        return 3;\n    }\n}\n"},
		{"data.json", R"({"name": "ft", "items": [1, 2, 3], "nested": {"ok": true}})" "\n"},
		{"table.csv", "name,count\nalpha,1\nbeta,2\ngamma,3\n"},
		{"app.log", "2026-12-08 10:00:00 INFO started\n"
			"2026-12-08 10:00:01 ERROR disk full\n2026-12-08 10:00:02 INFO retried\n"},
		{"other.txt", "alpha 1\nbeta 23\ngamma 333\n"},
		{"sub/inner.txt", "inner line\n"},
		{"tests/passing.php", "<?php\necho \"PASS one\\nPASS two\\n\\n2 passed, 0 failed\\n\";\n"},
		{"web/index.html", PAGE},
		{"latin1.txt", "caf\xE9 cr\xE8me\n"},
		// Written in two parts, so that no search for keys takes this file for one that holds a key.
		{"settings.env", "AWS_KEY=AKIA" "IOSFODNN7EXAMPLE\n"},
	};
}

conformanceFixtures::conformanceFixtures(testCase& test)
	: test(test), root(test.newFolder()), folder(root + "/files") {}

conformanceFixtures::replacements conformanceFixtures::prepare(const Strings& needs) {
	sleeper.reset();
	rebuildFolder();
	replacements values = {{"{dir}", folder}};
	for(const std::string& need : needs) values.merge(service(need));
	return values;
}

void conformanceFixtures::rebuildFolder() {
	programAnswer::of({"rm", "-rf", folder});
	for(const auto& [name, content] : FILES) test.write(folder + "/" + name, content);
	testArchives::writeZip(folder + "/bundle.zip",
		{{.name = "readme.txt", .content = "inside the zip\n"}, {.name = "docs/guide.txt", .content = "a guide\n"}});
	testArchives::writeZip(folder + "/newer.zip",
		{{.name = "readme.txt", .content = "inside the new zip\n"}, {.name = "docs/faq.txt", .content = "a faq\n"}});
}

conformanceFixtures::replacements conformanceFixtures::service(const std::string& need) {
	// An example may stop it, so every run has one of its own.
	if(need == "sleeper") return freshSleeper();
	if(!services.contains(need)) services[need] = started(need);
	return services[need];
}

conformanceFixtures::replacements conformanceFixtures::started(const std::string& need) {
	if(need == "httpServer" || need == "listeningPort") return webServer();
	if(need == "dnsServer") return dnsServer();
	if(need == "tlsServer") return tlsServer();
	if(need == "gitRepo") return repository();
	test.stop("conformance has no fixture named " + need);
}

conformanceFixtures::replacements conformanceFixtures::webServer() {
	const std::string site = root + "/docroot";
	test.write(site + "/index.html", PAGE);
	const fakeServer& server = servers.emplace_back(fakeServer::ofFolder(site));
	return {{"{url}", server.url() + "/"}, {"{port}", server.portText()}};
}

conformanceFixtures::replacements conformanceFixtures::dnsServer() {
	names.emplace();
	return {{"{dns}", names->place()}};
}

conformanceFixtures::replacements conformanceFixtures::tlsServer() {
	const std::string pem = root + "/self.pem";
	test.write(pem, testCertificate({.commonName = "ft.test", .names = {"DNS:ft.test", "IP:127.0.0.1"}}).withKey());
	const fakeServer& server = servers.emplace_back([](servedConnection&) {}, pem);
	return {{"{tlsPort}", server.portText()}};
}

// With one commit, one changed file and one untracked file. The examples only read it.
conformanceFixtures::replacements conformanceFixtures::repository() {
	const std::string place = root + "/repo";
	test.write(place + "/tracked.txt", "one\n");
	programAnswer::ofShell("git init -q && git config user.email ft@test && git config user.name ft"
		" && git add tracked.txt && git commit -q -m first", {.folder = place});
	test.write(place + "/tracked.txt", "one\ntwo\n");
	test.write(place + "/new.txt", "new\n");
	return {{"{repo}", place}};
}

conformanceFixtures::replacements conformanceFixtures::freshSleeper() {
	// A word of this test's own, as the tests beside it have sleepers too.
	const std::string ownWord = SLEEPER + "-" + std::to_string(::getpid());
	sleeper.emplace(startedProgram::sleeper({ownWord}));
	return {{"{pid}", sleeper->pidText()}, {SLEEPER, ownWord}};
}
