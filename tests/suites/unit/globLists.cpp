// Globs that name several things: brace lists as the shell expands them, a | between globs, ** segments, excluded
// paths, and the pieces of a list that matched nothing.
#include "folderCalls.h"
#include "regex.h"
#include "testCase.h"

namespace {
	void writePictures(testCase& test) {
		for(const std::string name : {"a.JPG", "b.png", "c.mp4", "d.gif", "e.txt"}) test.write("pictures/" + name, name);
	}

	void checkFound(testCase& test, const std::string& label, const programAnswer& run, const std::string& start) {
		test.check(label, run.exit == 0 && text::startsWith(run.output, start), run.all());
	}

	void braceLists(testCase& test) {
		writePictures(test);
		const programAnswer anyCase = test.ft({"find", "--iname", "*.{jpg,png,mp4}", "pictures"});
		test.check("find iname expands a brace list", anyCase.exit == 0 && text::startsWith(anyCase.output, "3 files")
			&& !anyCase.says("d.gif"), anyCase.all());
		const programAnswer beside = test.ft({"find", "--name", "*.{png,mp4},*.gif", "pictures"});
		test.check("find name takes a brace list beside a comma list", beside.exit == 0
			&& text::startsWith(beside.output, "3 files") && !beside.says("e.txt"), beside.all());
		checkFound(test, "find exclude expands a brace list", test.ft({"find", "--exclude", "*.{gif,txt}", "pictures"}),
			"3 files");
		checkFound(test, "hash name expands a brace list", test.ft({"hash", "--name", "*.{png,gif}", "pictures"}),
			"all 2 files differ");
		checkFound(test, "grep include expands a brace list",
			test.ft({"grep", "-r", "-c", "--include", "*.{png,txt}", ".", "pictures"}), "2 of 2 files match");
		const programAnswer path = test.ft({"ls", "pictures/*.{png,gif}"});
		test.check("a path glob expands a brace list", path.exit == 0 && text::startsWith(path.output, "2 files")
			&& path.says("b.png") && path.says("d.gif"), path.all());
	}

	void barLists(testCase& test) {
		writePictures(test);
		checkFound(test, "hash iname splits at a |", test.ft({"hash", "--iname", "*.jpg|*.png|*.mp4", "pictures"}),
			"all 3 files differ");
		const programAnswer beside = test.ft({"find", "--name", "*.png|*.{gif,mp4}", "pictures"});
		test.check("find name splits at a | beside a brace list", beside.exit == 0
			&& text::startsWith(beside.output, "3 files") && !beside.says("e.txt"), beside.all());
		checkFound(test, "find exclude splits at a |", test.ft({"find", "--exclude", "*.gif|*.txt", "pictures"}), "3 files");
		checkFound(test, "grep include splits at a |",
			test.ft({"grep", "-r", "-c", "--include", "*.png|*.txt", ".", "pictures"}), "2 of 2 files match");
		const programAnswer measured = test.ft({"du", "--name", "*.png|*.gif", "pictures"});
		test.check("du name splits at a |", measured.exit == 0 && measured.says("2 files"), measured.all());
	}

	// Zero or more folders, as git, rg and bash's globstar read it.
	void doubleStars(testCase& test) {
		for(const std::string name : {"top.php", "a/one.php", "a/b/two.php", "a/b/note.txt", ".hidden/x.php"}) {
			test.write("src/" + name, "needle\n");
		}
		const programAnswer every = test.ft({"grep", "-c", "needle", "src/**/*.php"});
		test.check("src/**/*.php takes the files in src itself and at every depth below it, dot folders left out",
			text::startsWith(every.output, "3 of 3 files match"), every.all());
		const programAnswer below = test.ft({"ls", "src/a/**"});
		test.check("src/a/** is every file below src/a", text::startsWith(below.output, "3 files"), below.all());
		const programAnswer none = test.ft({"grep", "-c", "needle", "src/a/b/**/*.php"});
		test.check("a ** with no folder under it still takes the folder before it",
			text::startsWith(none.output, "1 of 1 file"), none.all());
	}

	void writeMedia(testCase& test) {
		for(const std::string name : {"a.jpg", "b.jpg", ".trash/d.jpg"}) test.write("media/" + name, "A");
		for(const std::string name : {"c.jpg", ".trash/c.jpg"}) test.write("media/" + name, "C");
		test.write("media/e.jpg", "E");
	}

	void excludedPaths(testCase& test) {
		writeMedia(test);
		const programAnswer whole = test.ft({"hash", "--compare", "media"});
		test.check("hash compare counts the trash without an exclude", whole.says("2 duplicate groups"), whole.output);
		for(const std::string entry : {"media/.trash", "./media/.trash/", ".trash/"}) {
			const programAnswer run = folderCalls::ft(test, {"hash", "--compare", "--exclude", entry, "media"});
			test.check("hash exclude " + entry + " passes over media/.trash", run.exit == 0
				&& text::startsWith(run.output, "4 files: 2 identical, 2 differ; 1 duplicate group") && !run.says(".trash"),
				run.all());
		}
		const programAnswer found = folderCalls::ft(test, {"find", "--exclude", "media/.trash", "media"});
		test.check("find exclude takes a path relative to the base", found.exit == 0
			&& text::startsWith(found.output, "4 files") && !found.says(".trash") && !found.says("matched nothing"),
			found.all());
		const programAnswer one = test.ft({"find", "--exclude", ".trash/c.jpg", "media"});
		test.check("find exclude takes a path relative to the folder searched, leaving its neighbours",
			one.exit == 0 && one.says(".trash/d.jpg") && !one.says(".trash/c.jpg"), one.all());
		const programAnswer searched = folderCalls::ft(test, {"grep", "-r", "-c", "--exclude", "media/.trash", "C", "media"});
		test.check("grep exclude takes a path as well",
			searched.exit == 0 && text::startsWith(searched.output, "1 of 4 files match"), searched.all());
	}

	void excludesOfNothing(testCase& test) {
		writeMedia(test);
		const programAnswer found = folderCalls::ft(test, {"find", "--exclude", "media/x,.trash", "media"});
		test.check("find names an exclude entry that matched nothing in its verdict", found.exit == 0
			&& regex::matches(R"(~^4 files[^\n]*; exclude media/x matched nothing\n~)", found.output), found.all());
		const programAnswer none = folderCalls::ft(test, {"find", "--name", "*.none", "--exclude", "media/x", "media"});
		test.check("find that matched nothing names the exclude entry too", none.exit == 2
			&& text::contains(none.verdict(), "; exclude media/x matched nothing"), none.output);
		const programAnswer hashed = folderCalls::ft(test, {"hash", "--compare", "--exclude", "media/x", "media"});
		test.check("hash names an exclude entry that matched nothing in its verdict", hashed.exit == 0 && regex::matches(
			R"(~^[^\n]*2 duplicate groups[^\n]*; exclude media/x matched nothing\n~)", hashed.output), hashed.output);
	}

	// Without these words, the files one sound piece of a mangled list finds read as the whole answer.
	void piecesOfNothing(testCase& test) {
		writeMedia(test);
		const programAnswer hashed = test.ft({"hash", "--compare", "--exclude", ".trash", "--iname", "*.JPG,*.png|*.mp4",
			"media"});
		test.check("hash names the iname pieces that matched nothing in its verdict", hashed.exit == 0 && regex::matches(
			R"(~^[^\n]*1 duplicate group[^\n]*; iname \*\.png, \*\.mp4 matched nothing\n~)", hashed.output), hashed.all());
		const programAnswer found = test.ft({"find", "--name", "*.jpg|*.gif", "media"});
		test.check("find names a name piece that matched nothing",
			found.exit == 0 && text::contains(found.verdict(), "; name *.gif matched nothing"), found.all());
		const programAnswer measured = test.ft({"du", "--iname", "*.JPG,*.mp4", "media"});
		test.check("du names an iname piece that matched nothing",
			measured.exit == 0 && text::contains(measured.verdict(), "; iname *.mp4 matched nothing"), measured.all());
		const programAnswer none = test.ft({"find", "--name", "*.none,*.gone", "media"});
		test.check("find that found nothing leaves its pieces to the answer, which names them",
			none.exit == 2 && !none.says("matched nothing"), none.all());
	}

	void quotedPieces(testCase& test) {
		writeMedia(test);
		const programAnswer json = test.ft({"hash", "--compare", "--iname", R"({"*": "*.jpg,*.png,*.mp4"}|)", "media"});
		test.check("hash refuses an iname piece shaped like JSON, naming what came and the form expected", json.exit == 1
			&& json.complains(R"(iname got '{"*": "*.jpg,*.png,*.mp4"}|')") && json.complains("holds a quote")
			&& json.complains(R"(iname="*.jpg,*.png")") && json.output.empty(), json.all());
		const programAnswer quoted = test.ft({"find", "--name", R"("*.jpg","*.png")", "media"});
		test.check("find refuses quoted name pieces too",
			quoted.exit == 1 && quoted.complains("name got") && quoted.output.empty(), quoted.all());
	}

	// The command line reads a copied quote as ft-mcp does.
	void quotedValues(testCase& test) {
		writeMedia(test);
		const programAnswer both = test.ft({"find", "--size", "\"-2\"", "--limit", "'5'", "media"});
		test.check("find reads a quoted size and limit without the quotes, and says so", both.exit == 0 && both.says("a.jpg")
			&& both.says("note: size was read as -2, without the quotes around it")
			&& both.says("note: limit was read as 5, without the quotes around it"), both.all());
		const programAnswer none = test.ft({"find", "--size", "\"+4096\"", "media"});
		test.check("find that finds nothing still says how it read a quoted size",
			none.exit == 2 && none.says("note: size was read as +4096, without the quotes around it"), none.all());
		const programAnswer plain = test.ft({"find", "--name", "*.jpg", "media"});
		test.check("a value without quotes gets no reading", plain.exit == 0 && !plain.says("without the quotes"),
			plain.output);
	}

	const testGroup GROUP("unit", {{"brace lists in globs", braceLists}, {"globs split at a bar", barLists},
		{"globs with **", doubleStars}, {"excluded paths", excludedPaths},
		{"excludes that matched nothing", excludesOfNothing},
		{"names that matched nothing", piecesOfNothing}, {"names given in quotes", quotedPieces},
		{"values given in quotes", quotedValues}});
}
