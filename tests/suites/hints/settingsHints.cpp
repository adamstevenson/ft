// A config file read after another of its name is compared with it, and ft diff compares two of them key by key.
#include "files.h"
#include "regex.h"
#include "testCase.h"

#include <algorithm>
#include <unistd.h>

namespace {
	const std::string BASELINE_YAML = R"(# storefront application settings
app:
  name: storefront
  debug: false
server:
  port: 8080
  workers: 4
db:
  host: db.internal
  pool_size: 20
cache:
  backend: redis
  ttl: 600
log:
  level: info
  format: json
)";
	// The same settings in another order, indentation and spelling.
	const std::string REORDERED_YAML = R"(server:
    workers: 4
    port: "8080"
app:
    debug: False
    name: 'storefront'
cache:
    ttl: 600
    backend: "redis"
db:
    pool_size: 20
    host: db.internal   # primary
log:
    format: json
    level: "info"
)";
	const std::string FLOW_YAML = R"(log: {format: json, level: info}
cache:
    ttl: '600'   # ten minutes
    backend: redis
app:
    debug: false
    name: "storefront"
db:
    pool_size: 20
    host: db.internal
server:
    workers: 4
    port: 8080
)";
	const std::string BASELINE_INI = R"(; storefront PHP settings (baseline)
memory_limit = 256M
max_execution_time = 30
display_errors = Off
upload_max_filesize = 20M
opcache.enable = On
)";
	const std::string BASELINE_JSON = R"({
  "search": {
    "engine": "opensearch",
    "suggest": true
  },
  "checkout": {
    "one_click": false,
    "currencies": 3
  }
}
)";

	void writeHosts(testCase& test) {
		test.write("baseline/app.yaml", BASELINE_YAML);
		test.write("hosts/web1/app.yaml", REORDERED_YAML);
		test.write("hosts/web2/app.yaml", text::replace("ttl: 600", "ttl: 300", BASELINE_YAML));
		test.write("hosts/web4/app.yaml", FLOW_YAML);
		test.write("hosts/web5/app.yaml", "app:\n  name: [storefront\n");
		test.write("baseline/php.ini", BASELINE_INI);
		test.write("hosts/web2/php.ini", text::replace("Off", "off", text::replace("256M", "512M", BASELINE_INI)));
		test.makeFolder("hosts/web1");
		test.makeLink("../../baseline/php.ini", "hosts/web1/php.ini");
		test.write("baseline/.env", "APP_ENV=production\nQUEUE=redis\n");
		test.write("hosts/web1/.env",
			"# web1\nAPP_ENV=\"production\"\nQUEUE=redis\nDB_PASSWORD=\"iXW9oJ6XccsHexJXMWMG\"\n");
		test.write("baseline/features.json", BASELINE_JSON);
		test.write("hosts/web2/features.json", BASELINE_JSON);
		test.write("hosts/cache1/features.json", text::replace("    \"currencies\": 3\n  }\n",
			"    \"currencies\": 3\n  },\n  \"experimental\": {\n    \"prefetch\": true\n  }\n", BASELINE_JSON));
		test.write("docs/a/README.md", "# storefront\nttl: 600\n");
		test.write("docs/b/README.md", "# storefront\nttl: 300\n");
	}

	// The note a read of the file gets after reads of the others, '' when it gets none.
	std::string settingsNote(const testCase& test, const std::string& file, const Strings& shownBefore) {
		Strings shown;
		for(const std::string& name : shownBefore) shown.push_back(test.pathOf(name));
		const programAnswer read = test.ft(
			{"--relative-to", test.folder(), "show", "--shown", text::join("\n", shown), test.pathOf(file)});
		for(const std::string& note : read.notes()) {
			if(text::startsWith(note, "differs from ")) return note;
		}
		return "";
	}

	// The keys ft diff names as changed or only in one file, sorted.
	Strings diffedKeys(const programAnswer& diff) {
		Strings keys;
		for(const regex::match& row : regex::all("~^  (?:changed|only in \\S+:) (.+?):~m", diff.output)) {
			keys.push_back(row[1]);
		}
		std::sort(keys.begin(), keys.end());
		return keys;
	}

	// The keys a settings note names, sorted.
	Strings notedKeys(const std::string& note) {
		const auto found = regex::first("~ settings?: (.*); ft_diff ~", note);
		if(!found) return {};
		Strings keys;
		for(const std::string& setting : text::split(", ", (*found)[1])) {
			keys.push_back(text::split(" ", regex::replace("~^only (?:here|there): ~", "", setting))[0]);
		}
		std::sort(keys.begin(), keys.end());
		return keys;
	}

	void differingSettings(testCase& test) {
		writeHosts(test);
		test.same("a YAML file read after its baseline names the setting that differs, both values, and the ft_diff call",
			settingsNote(test, "hosts/web2/app.yaml", {"baseline/app.yaml"}),
			"differs from baseline/app.yaml (shown earlier) in 1 setting: cache.ttl 300 vs 600; "
			"ft_diff file=hosts/web2/app.yaml against=baseline/app.yaml compares them key by key");
		test.same("an INI file read after its baseline names the setting that differs, and not a boolean spelled in "
			"another case",
			settingsNote(test, "hosts/web2/php.ini", {"baseline/php.ini"}),
			"differs from baseline/php.ini (shown earlier) in 1 setting: memory_limit 512M vs 256M; "
			"ft_diff file=hosts/web2/php.ini against=baseline/php.ini compares them key by key");
		const std::string json = settingsNote(test, "hosts/cache1/features.json", {"baseline/features.json"});
		test.check("a JSON file names a setting only it holds by its dotted key", text::contains(json,
			"in 1 setting: only here: experimental.prefetch; ft_diff file=hosts/cache1/features.json against="), json);
		const std::string here = settingsNote(test, "hosts/web1/.env", {"baseline/.env"});
		test.check("a .env file compares values with their quotes taken off and names the key only it holds",
			text::contains(here, "in 1 setting: only here: DB_PASSWORD;"), here);
		const std::string there = settingsNote(test, "baseline/.env", {"hosts/web1/.env"});
		test.check("a setting only the earlier file holds is named as only there",
			text::contains(there, "in 1 setting: only there: DB_PASSWORD;"), there);
		for(const std::string file : {"web2/app.yaml", "web2/php.ini", "cache1/features.json", "web1/.env"}) {
			const std::string onHost = "hosts/" + file;
			const std::string inBaseline = "baseline/" + text::split("/", file)[1];
			const programAnswer diff = test.ft({"diff", onHost, inBaseline});
			const Strings noted = notedKeys(settingsNote(test, onHost, {inBaseline}));
			test.check("the note on " + onHost + " names the keys ft_diff names", diff.exit == 0 && !noted.empty()
				&& noted == diffedKeys(diff), text::join(", ", noted) + " " + diff.output);
		}
	}

	void noDifference(testCase& test) {
		writeHosts(test);
		test.same("YAML key order, indentation, quotes, comments and a boolean's letter case are no difference",
			settingsNote(test, "hosts/web1/app.yaml", {"baseline/app.yaml"}), "");
		test.same("a file of the same settings in another layout gets no note",
			settingsNote(test, "hosts/web4/app.yaml", {"baseline/app.yaml"})
				+ settingsNote(test, "hosts/web2/features.json", {"baseline/features.json"}), "");
		test.same("two files of one name that are no config files get no note",
			settingsNote(test, "docs/b/README.md", {"docs/a/README.md"}), "");
		test.same("a config file that does not parse gets no note",
			settingsNote(test, "hosts/web5/app.yaml", {"baseline/app.yaml"}), "");
		test.same("a file read again, or through a link to it, is not compared with itself",
			settingsNote(test, "baseline/php.ini", {"baseline/php.ini"})
				+ settingsNote(test, "hosts/web1/php.ini", {"baseline/php.ini"}), "");
		const programAnswer alone = test.ft({"show", "hosts/web2/app.yaml"});
		test.check("a read given no earlier files gets no note", alone.exit == 0 && !alone.says("differs from"), alone.all());
	}

	void severalEarlierFiles(testCase& test) {
		writeHosts(test);
		const std::string withBaseline = settingsNote(test, "hosts/web2/app.yaml",
			{"hosts/web1/app.yaml", "baseline/app.yaml"});
		test.check("of several earlier files of the name, the one in a baseline folder is compared with",
			text::startsWith(withBaseline, "differs from baseline/app.yaml (shown earlier) in 1 setting:"), withBaseline);
		test.same("with no baseline folder among them, the first file shown is compared with",
			settingsNote(test, "hosts/web2/app.yaml", {"hosts/web1/app.yaml", "hosts/web4/app.yaml"}),
			"differs from hosts/web1/app.yaml (shown earlier) in 1 setting: cache.ttl 300 vs 600; "
			"ft_diff file=hosts/web2/app.yaml against=hosts/web1/app.yaml compares them key by key");
	}

	// The note is beside the read, which must not fail for it.
	void unreadableEarlierFile(testCase& test) {
		if(::getuid() == 0) return;
		test.write("closed/limits.ini", "a = 1\n");
		files::setMode("closed/limits.ini", 0);
		test.write("open/limits.ini", "a = 2\n");
		const programAnswer shown = test.ft({"show", "--shown", "closed/limits.ini", "open/limits.ini"});
		test.check("a file is shown though the one shown before it can no more be read", shown.exit == 0
			&& shown.says("1:a = 2") && shown.errors.empty(), shown.all());
	}

	void manySettings(testCase& test) {
		test.write("many/a/limits.ini", "a = 1\nb = 1\nc = 1\nd = 1\ne = 1\nf = 1\ng = 1\n");
		test.write("many/b/limits.ini", "a = 2\nb = 2\nc = 2\nd = 2\ne = 2\nf = 2\ng = 2\n");
		test.same("more than five differences are counted, the first five by key named",
			settingsNote(test, "many/b/limits.ini", {"many/a/limits.ini"}),
			"differs from many/a/limits.ini (shown earlier) in 7 settings: a 2 vs 1, b 2 vs 1, c 2 vs 1, d 2 vs 1, e 2 vs 1 "
			"and 2 more; ft_diff file=many/b/limits.ini against=many/a/limits.ini compares them key by key");
		test.write("many/a/big.yaml", text::repeat("# padding line of a large settings file\n", 1800) + "ttl: 600\n");
		test.write("many/b/big.yaml", "ttl: 300\n");
		test.same("a config file larger than 64KB is not compared",
			settingsNote(test, "many/b/big.yaml", {"many/a/big.yaml"}), "");
	}

	// The note says ft_diff compares them key by key, so it must, for every format the note reads.
	void diffByKey(testCase& test) {
		test.write("web4/app.yaml", FLOW_YAML);
		test.write("baseline/app.yaml", BASELINE_YAML);
		const programAnswer layouts = test.ft({"diff", "web4/app.yaml", "baseline/app.yaml"});
		test.check("diff reads two YAML files of the same settings as the same data", layouts.exit == 0
			&& text::startsWith(layouts.output, "web4/app.yaml and baseline/app.yaml hold the same YAML data"), layouts.all());

		test.write("a/hosts.yaml",
			"hosts:\n  - a\n  - b\nmotd: |\n  hello\n  world\nports: [80, 443]\nusers:\n  - name: x\n    role: admin\n");
		test.write("b/hosts.yaml",
			"hosts: [a, c]\nmotd: |\n  hello\n  world\nports:\n- \"80\"\n- '443'\nusers:\n- name: x\n  role: user\n");
		const programAnswer lists = test.ft({"diff", "a/hosts.yaml", "b/hosts.yaml"});
		test.check("diff reads YAML lists, block text and flow collections alike, naming list items by index", lists.exit == 0
			&& lists.says("differ as YAML data in 2 leaves: 2 changed")
			&& diffedKeys(lists) == Strings{"hosts[1]", "users[0].role"}, lists.all());

		test.write("a/anchors.yaml", "base: &base\n  ttl: 600\nweb:\n  <<: *base\n");
		test.write("b/anchors.yaml", "base: &base\n  ttl: 300\nweb:\n  <<: *base\n");
		const programAnswer anchors = test.ft({"diff", "a/anchors.yaml", "b/anchors.yaml"});
		test.check("diff compares YAML with anchors as text, since it does not resolve them", anchors.exit == 0
			&& !anchors.says("YAML data") && anchors.says("+  ttl: 300"), anchors.all());

		test.write("a/.env", "export A=1\nB='x y' # the b\n");
		test.write("b/.env", "A=1\nB=\"x y\"\n");
		const programAnswer variables = test.ft({"diff", "a/.env", "b/.env"});
		test.check("diff reads .env files with export, quotes and comments as the same data", variables.exit == 0
			&& text::contains(variables.verdict(), "hold the same .env data"), variables.all());
	}

	// Off and off are one value to PHP's INI and to YAML, so to call them different would be a false drift.
	void booleans(testCase& test) {
		test.write("a/app.yaml", "debug: false\ncache: true\nlegacy: no\nverbose: \"False\"\nmode: off\n");
		test.write("b/app.yaml", "debug: FALSE\ncache: True\nlegacy: No\nverbose: false\nmode: OFF\n");
		const programAnswer sameYaml = test.ft({"diff", "a/app.yaml", "b/app.yaml"});
		test.check("diff reads YAML true/false and yes/no/on/off in their three casings as booleans, quoted or not",
			sameYaml.exit == 0 && text::contains(sameYaml.verdict(), "hold the same YAML data"), sameYaml.all());
		test.write("b/app.yaml", "debug: true\ncache: True\nlegacy: No\nverbose: false\nmode: oFF\n");
		const programAnswer changedYaml = test.ft({"diff", "a/app.yaml", "b/app.yaml"});
		test.check("diff still names a YAML boolean that changed, and reads a mixed-case word as text", changedYaml.exit == 0
			&& diffedKeys(changedYaml) == Strings{"debug", "mode"} && changedYaml.says("changed debug: false -> true"),
			changedYaml.all());

		test.write("a/php.ini", "display_errors = Off\nlog_errors = yes\nexpose = none\nshort_tags = \"off\"\n");
		test.write("b/php.ini", "display_errors = off\nlog_errors = TRUE\nexpose = No\nshort_tags = Off\n");
		const programAnswer ini = test.ft({"diff", "a/php.ini", "b/php.ini"});
		test.check("diff reads unquoted INI on/yes/true and off/no/false/none as booleans in any case, a quoted one as text",
			ini.exit == 0 && diffedKeys(ini) == Strings{"short_tags"} && ini.says("changed short_tags: \"off\" -> false"),
			ini.all());
		test.write("b/php.ini", "display_errors = On\nlog_errors = yes\nexpose = none\nshort_tags = \"off\"\n");
		const std::string note = settingsNote(test, "b/php.ini", {"a/php.ini"});
		test.check("a note names an INI boolean that changed",
			text::contains(note, "in 1 setting: display_errors true vs false;"), note);
	}

	const testGroup GROUP("hints", {{"settings that differ", differingSettings},
		{"settings that do not differ", noDifference}, {"several earlier files", severalEarlierFiles},
		{"an earlier file that cannot be read", unreadableEarlierFile}, {"many settings", manySettings},
		{"a diff by key", diffByKey},
		{"booleans in settings", booleans}});
}
