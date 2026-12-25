// ft diff of structured files, compared as data first, and of archives, which ft archive compares.
#include "testArchives.h"
#include "testCase.h"

namespace {
	const std::string LEFT_OUT = "left out";

	void writeApp(testCase& test) {
		test.write("a.json", R"({"name":"app","db":{"host":"x","port":5432},"tags":["a","b"]})" "\n");
	}

	void reformatted(testCase& test) {
		writeApp(test);
		test.write("b.json", "{\n    \"tags\": [\"a\", \"b\"],\n    \"db\": {\"port\": 5432, \"host\": \"x\"},\n"
			"    \"name\": \"app\"\n}\n");
		const programAnswer run = test.ft({"diff", "a.json", "b.json"});
		test.check("diff says a reindent and key reorder of JSON is the same data", run.exit == 0
			&& run.says("hold the same JSON data; only formatting and key order differ"), run.all());
		test.check("diff leaves out the text diff of reformatted JSON and says how to see it",
			!run.says("+    \"tags\"") && !run.says("text diff:")
			&& run.says("\nnote: the text diff is left out, as it is mostly formatting; limit=200 shows it\n"), run.output);
		const programAnswer recorded = test.ft({"--records", "diff", "a.json", "b.json"});
		test.check("diff hands on the text diff it left out as data",
			text::contains(recorded.json()["data"].text(), "+    \"tags\""), recorded.output);
		const programAnswer limited = test.ft({"diff", "--limit", "200", "a.json", "b.json"});
		test.check("diff with a limit shows the text diff of reformatted JSON",
			limited.says("text diff:\n") && limited.says("+    \"tags\"") && !limited.says(LEFT_OUT), limited.output);
	}

	std::string wideField(const std::string& indent, int number, const std::string& leaves) {
		return indent + "\"key" + std::to_string(number) + "\": {\n" + indent + indent + "\"on\": true,\n" + indent + indent
			+ "\"size\": " + leaves + "\n" + indent + "}";
	}

	Strings wideFields(const std::string& indent) {
		Strings fields;
		for(int number = 0; number < 30; number++) fields.push_back(wideField(indent, number, std::to_string(number)));
		return fields;
	}

	std::string objectOf(const Strings& fields) {
		return "{\n" + text::join(",\n", fields) + "\n}\n";
	}

	void oneLeafOfMany(testCase& test) {
		test.write("wide.json", objectOf(wideFields("    ")));
		Strings changed = wideFields("  ");
		changed[7] = wideField("  ", 7, "70");
		test.write("wider.json", objectOf(Strings(changed.rbegin(), changed.rend())));
		const programAnswer leaf = test.ft({"diff", "wide.json", "wider.json"});
		test.check("diff of reindented JSON with one changed leaf shows the leaf and not the text diff",
			leaf.says("  changed key7.size: 7 -> 70\n") && !leaf.says("@@") && leaf.says(LEFT_OUT), leaf.output);
		changed[9] = wideField("  ", 9, "9,\n    \"note\": \"" + text::repeat("long ", 40) + "\"");
		test.write("wider.json", objectOf(Strings(changed.rbegin(), changed.rend())));
		const programAnswer note = test.ft({"diff", "wide.json", "wider.json"});
		test.check("diff keeps the text diff when a leaf is too long to show whole", note.says("@@"), note.output);
	}

	void leaves(testCase& test) {
		test.write("id1.json", "{\"id\":12345678901234567890}\n");
		test.write("id2.json", "{\"id\":12345678901234567891}\n");
		const programAnswer numbers = test.ft({"diff", "id1.json", "id2.json"});
		test.check("diff tells apart two numbers too big for an integer", numbers.says("differ as JSON data in 1 leaf"),
			numbers.output);
		writeApp(test);
		test.write("c.json", R"({"name":"app2","db":{"host":"x"},"tags":["a","b"],"new":true})" "\n");
		const programAnswer three = test.ft({"diff", "a.json", "c.json"});
		test.check("diff names exactly the changed JSON leaves, and the file that alone holds each other one", three.exit == 0
			&& three.says("differ as JSON data in 3 leaves: 1 changed, 1 only in a.json, 1 only in c.json")
			&& three.says("  changed name: \"app\" -> \"app2\"\n  only in a.json: db.port: 5432\n  only in c.json: new: true\n"
				"text diff:\n"), three.all());
		test.write("list1.json", R"({"items":[1,2]})");
		test.write("list2.json", R"({"items":[1,2,3]})");
		const programAnswer item = test.ft({"diff", "list1.json", "list2.json"});
		test.check("diff names a list item by its index", item.says("only in list2.json: items[2]: 3"), item.output);
	}

	void iniFiles(testCase& test) {
		test.write("one.ini", "[db]\nhost = x\nport = 1\n[web]\nname = y\n");
		test.write("two.ini", "[web]\nname=y\n\n[db]\nport=1\nhost=x\n");
		test.write("three.ini", "[web]\nname=y\n\n[db]\n; the old port\nport=1\nhost=x\n");
		const programAnswer reordered = test.ft({"diff", "one.ini", "two.ini"});
		test.check("diff leaves out the text diff of a reordered ini file", !reordered.says("@@") && reordered.says(LEFT_OUT),
			reordered.output);
		const programAnswer commented = test.ft({"diff", "one.ini", "three.ini"});
		test.check("diff keeps the text diff when an ini comment changed, which no leaf shows",
			commented.says("+; the old port"), commented.output);
	}

	void emptySections(testCase& test) {
		test.write("plain.ini", "[db]\nhost = x\n[web]\nname = y\n");
		test.write("added.ini", "[db]\nhost = x\n[cache]\n[web]\nname = y\n");
		test.write("moved.ini", "[cache]\n[web]\nname = y\n[db]\nhost = x\n");
		test.answers("a section with nothing in it is a difference", test.ft({"diff", "plain.ini", "added.ini"}), 0,
			"only in added.ini: [cache]");
		test.answers("on either side", test.ft({"diff", "added.ini", "plain.ini"}), 0, "only in added.ini: [cache]");
		test.answers("and none where it only moved", test.ft({"diff", "added.ini", "moved.ini"}), 0, "hold the same");
	}

	void iniLists(testCase& test) {
		test.write("plain.ini", "a[] = 1\na[] = 2\na[7] = 3\na[] = 4\n"
			"b[-5] = 1\nb[] = 2\nc[x] = 1\nc[07] = 2\nc[] = 3\n");
		test.write("named.ini", "a[0] = 1\na[1] = 2\na[7] = 3\na[8] = 4\n"
			"b[-5] = 1\nb[-4] = 2\nc[x] = 1\nc[07] = 2\nc[0] = 3\n");
		test.answers("name[] = goes on after the highest number, as in PHP",
			test.ft({"diff", "plain.ini", "named.ini"}), 0, "hold the same");
	}

	void envComments(testCase& test) {
		test.write("one.env", "COLOR=#fff\nEMPTY= # a note\nPLAIN=a#b # another\n");
		test.write("two.env", "PLAIN='a#b'\nCOLOR='#fff'\nEMPTY=\n");
		test.write("three.env", "COLOR=#000\nEMPTY= # a note\nPLAIN=a#b # another\n");
		const programAnswer same = test.ft({"diff", "one.env", "two.env"});
		test.check("a # starts a comment only after a blank", same.exit == 0 && !same.says("changed"), same.all());
		test.answers("and right after the = is part of the value", test.ft({"diff", "one.env", "three.env"}), 0,
			"changed COLOR");
	}

	void foldedText(testCase& test) {
		struct writing {
			std::string block;
			std::string quoted;
		};
		const std::vector<writing> writings = {
			{"  one\n  two\n", R"(one two\n)"}, {"  one\n\n  two\n", R"(one\ntwo\n)"},
			{"  one\n    in\n  two\n", R"(one\n  in\ntwo\n)"},
			{"  one\n\n    in\n    on\n\n  two\n", R"(one\n\n  in\n  on\n\ntwo\n)"},
			{"\n  one\n  two\n", R"(\none two\n)"}, {"  one\n   \n  two\n", R"(one\n \ntwo\n)"}};
		for(const auto& [block, quoted] : writings) {
			test.write("folded.yaml", "a: >\n" + block + "b: 1\n");
			test.write("quoted.yaml", "b: 1\na: \"" + quoted + "\"\n");
			const programAnswer answer = test.ft({"diff", "folded.yaml", "quoted.yaml"});
			test.answers("folded YAML text is " + quoted, answer, 0, "hold the same");
		}
	}

	void archives(testCase& test) {
		for(const std::string packed : {"old", "new"}) {
			testArchives::writeZip(packed + ".zip", {{.name = "readme.txt", .content = "the " + packed + " text\n"}});
		}
		const programAnswer both = test.ft({"diff", "old.zip", "new.zip"});
		test.check("diff of two archives names the ft_archive compare call", both.exit == 0 && both.says("note: ft_archive"
			" action=\"compare\" archive=\"old.zip\" against=\"new.zip\" lists what differs inside them"), both.all());
		test.write("blob.bin", std::string("a\0b", 3));
		const programAnswer one = test.ft({"diff", "old.zip", "blob.bin"});
		test.check("diff of an archive and another binary file names no archive call",
			one.says("are binary and differ") && !one.says("ft_archive"), one.all());
	}

	const testGroup GROUP("unit", {{"diff of reformatted JSON", reformatted},
		{"diff of one leaf among many", oneLeafOfMany}, {"diff of JSON leaves", leaves},
		{"diff of ini files", iniFiles}, {"diff of ini sections with nothing in them", emptySections},
		{"diff of ini lists", iniLists}, {"diff of comments in .env files", envComments},
		{"diff of folded YAML text", foldedText}, {"diff of archives", archives}});
}
