// Compressed files read as the text they hold, and archives in every format, made and read without another program.
#include "compression.h"
#include "mcpClient.h"
#include "testCase.h"
#include "testEnvironment.h"

namespace {
	struct fileFormat {
		std::string name;
		std::string suffix;
	};

	const std::vector<fileFormat> FORMATS = {{"gzip", ".gz"}, {"xz", ".xz"}, {"bzip2", ".bz2"}, {"zstd", ".zst"},
		{"lz4", ".lz4"}, {"brotli", ".br"}, {"lzma", ".lzma"}};

	std::string packedText(const std::string& plain, const std::string& format) {
		return compression::packed(byteStream::ofText(plain), format)->rest();
	}

	// A PATH with tar and nothing that compresses.
	programOptions withoutCompressors(testCase& test) {
		const std::string programs = test.newFolder();
		test.makeLink("/usr/bin/tar", programs + "/tar");
		return {.environment = testEnvironment::with({{"PATH", programs}})};
	}

	void readersReadThem(testCase& test) {
		const std::string lines = "2026-11-27 ERROR one\n2026-11-27 INFO two\n2026-11-28 ERROR three\n";
		for(const auto& [format, suffix] : FORMATS) {
			const std::string name = "app.log" + suffix;
			test.write(name, packedText(lines, format));
			test.answers("show reads " + suffix, test.ft({"show", name}), 0, "2:2026-11-27 INFO two");
			test.answers("and names " + format, test.ft({"show", name}), 0, format + "-compressed, shown decompressed");
			test.answers("grep reads " + suffix, test.ft({"grep", "ERROR", name}), 0, "3:2026-11-28 ERROR three");
			test.answers("tally reads " + suffix, test.ft({"tally", "--pattern", "ERROR|INFO", name}), 0, "2  ERROR");
			test.answers("tail reads " + suffix, test.ft({"tail", name}), 0, "ERROR three");
			test.write("rows.csv" + suffix, packedText("city,count\nOslo,2\nOslo,3\n", format));
			test.answers("table reads .csv" + suffix, test.ft({"table", "--sum", "count", "rows.csv" + suffix}), 0, "5");
			test.write("data.json" + suffix, packedText("{\"a\": {\"b\": 7}}", format));
			test.answers("json reads .json" + suffix, test.ft({"json", "--path", "a.b", "data.json" + suffix}), 0, "7");
		}
	}

	void walksFindThem(testCase& test) {
		for(const auto& [format, suffix] : FORMATS) {
			test.write("logs/" + format + ".log" + suffix, packedText("a needle in " + format + "\n", format));
		}
		const programAnswer found = test.ft({"grep", "--recursive", "needle", "logs"});
		for(const auto& [format, suffix] : FORMATS) {
			test.check("a walk finds the match in " + suffix, found.says("logs/" + format + ".log" + suffix + ":1:"),
				found.all());
		}
		test.write("logs/cut.log.xz", packedText(std::string(200000, 'x') + "needle\n", "xz").substr(0, 60));
		test.answers("a damaged one is named", test.ft({"grep", "--recursive", "needle", "logs"}), 0,
			"logs/cut.log.xz (does not decompress");
		test.write("logs/fr.br", "a needle in Breton\n");
		test.answers("text named .br is searched as it is", test.ft({"grep", "--recursive", "Breton", "logs"}), 0,
			"logs/fr.br:1:");
	}

	void rotationsAreCounted(testCase& test) {
		test.write("logs/app.log", "ERROR now\n");
		test.write("logs/app.log.2.xz", packedText("ERROR then\n", "xz"));
		test.answers("a rotation in .xz is told", test.ft({"grep", "ERROR", "logs/app.log"}), 0,
			"logs/ also holds app.log.2.xz, older rotations of app.log not searched (1 more matching line, 2 with the 1 found "
			"here); ft_grep reads .xz, so name");
	}

	void tarsInEveryFormat(testCase& test) {
		test.write("pack/docs/a.txt", "read me\n");
		test.write("pack/run.sh", "echo\n", 0755);
		const programOptions bare = withoutCompressors(test);
		for(const auto& [format, suffix] : FORMATS) {
			const std::string archive = "pack.tar" + suffix;
			test.answers("create writes .tar" + suffix, test.ft({"archive", "create", archive, "pack"}, bare), 0,
				"created " + archive);
			test.same("which holds " + format, compression::formatOf(archive, test.read(archive)), format);
			test.answers("list reads it", test.ft({"archive", "list", archive}, bare), 0, "pack/docs/a.txt");
			test.answers("read reads a member", test.ft({"archive", "--member", "pack/docs/a.txt", "read", archive}, bare), 0,
				"1:read me");
			const std::string out = "out" + suffix;
			test.answers("extract writes it out", test.ft({"archive", "--to", out, "extract", archive}, bare), 0, "2 files");
			test.same("with its content", test.read(out + "/pack/docs/a.txt"), "read me\n");
			test.answers("compare finds the two the same", test.ft({"archive", "compare", archive, "pack.tar.gz"}, bare), 2,
				"same");
		}
		for(const char* suffix : {".gz", ".xz", ".bz2", ".zst"}) {
			const programAnswer listed = programAnswer::of({"tar", "-tf", std::string("pack.tar") + suffix});
			test.answers(std::string("tar reads .tar") + suffix, listed, 0, "pack/run.sh");
		}
		for(const char* name : {"a.tgz", "a.txz", "a.tbz2", "a.tzst", "a.tlz4", "a.tlz"}) {
			test.answers(std::string("the short name ") + name + " works", test.ft({"archive", "create", name, "pack"}), 0,
				"created");
			test.answers("and is read", test.ft({"archive", "list", name}), 0, "pack/run.sh");
		}
		test.answers("lzip is only read", test.ft({"archive", "create", "a.tar.lz", "pack"}), 1, "lzip is only read here");
	}

	void oneFile(testCase& test) {
		test.write("a.log", "first\nsecond\n");
		test.makeFolder("folder");
		for(const auto& [format, suffix] : FORMATS) {
			const std::string packed = "b.log" + suffix;
			test.answers("create compresses one file into " + suffix, test.ft({"archive", "create", packed, "a.log"}), 0,
				"created " + packed);
			test.answers("list names it less " + suffix, test.ft({"archive", "list", packed}), 0, "13  b.log");
			test.answers("extract writes it", test.ft({"archive", "--to", "out" + suffix, "extract", packed}), 0, "1 file");
			test.same("as it was", test.read("out" + suffix + "/b.log"), "first\nsecond\n");
		}
		test.answers("a folder is refused", test.ft({"archive", "create", "c.xz", "folder"}), 1, "name it .tar.xz or .zip");
		test.answers("so are two files", test.ft({"archive", "create", "c.xz", "a.log", "b.log.gz"}), 1,
			"would hold one compressed file");
		test.answers("a plain file named .xz is none", test.ft({"archive", "list", "a.log"}), 1, "not named like an archive");
		test.write("plain.xz", "text\n");
		test.answers("and one with the name but not the bytes", test.ft({"archive", "list", "plain.xz"}), 1,
			"is named .xz but is not xz-compressed");
	}

	void damagedTars(testCase& test) {
		std::string content;
		for(int number = 0; number < 40000; number++) content += std::to_string(number * 7919) + "\n";
		test.write("pack/big.txt", content);
		for(const auto& [format, suffix] : FORMATS) {
			const std::string archive = "whole.tar" + suffix;
			test.ft({"archive", "create", archive, "pack"});
			const std::string bytes = test.read(archive);
			test.write("cut.tar" + suffix, bytes.substr(0, bytes.size() / 2));
			test.answers("a .tar" + suffix + " cut off is refused", test.ft({"archive", "list", "cut.tar" + suffix}), 1,
				"does not decompress: unexpected end of file");
		}
	}

	void damagedTables(testCase& test) {
		const std::string packed = packedText("city,count\nOslo,2\nOslo,3\n", "gzip");
		const std::string refusal = "rows.csv.gz is gzip-compressed but does not decompress";
		constexpr std::size_t BEFORE_HEADER = 12;
		constexpr std::size_t IN_HEADER = 14;
		for(const std::size_t length : {BEFORE_HEADER, IN_HEADER}) {
			test.write("rows.csv.gz", packed.substr(0, length));
			const std::string cut = " cut after " + std::to_string(length) + " bytes";
			test.answers("a table" + cut, test.ft({"table", "rows.csv.gz"}), 1, refusal);
			test.answers("a column of one" + cut, test.ft({"stats", "--field", "count", "rows.csv.gz"}), 1, refusal);
		}
	}

	void nested(testCase& test) {
		test.write("docs/a.txt", "inside\n");
		test.ft({"archive", "create", "inner.tar.br", "docs"});
		test.ft({"archive", "create", "outer.tar.zst", "inner.tar.br"});
		test.answers("a file in a .tar.br in a .tar.zst is read",
			test.ft({"archive", "--member", "inner.tar.br/docs/a.txt", "read", "outer.tar.zst"}), 0, "1:inside");
	}

	void secretsInside(testCase& test) {
		const std::string key = "AKIA" + std::string("QWERTYUIOPASDFGH");
		test.write("env.txt.zst", packedText("aws_access_key_id = " + key + "\n", "zstd"));
		test.write("fr.br", "aws_access_key_id = " + key + "\n");
		test.answers("a key in a .zst is found", test.ft({"secrets", "env.txt.zst"}), 0, "env.txt.zst!env.txt:1");
		test.answers("and one in text that is named .br", test.ft({"secrets", "fr.br"}), 0, "fr.br:1");
	}

	void routes(testCase& test) {
		mcpClient server;
		const Json compressing = Json::object({{"command", "xz"}, {"args", Json::list({"-k", "a.log"})}});
		const mcpClient::reply refused = server.call("ft_exec", compressing);
		test.check("ft_exec xz is told of ft_archive", refused.isError && refused.says("ft_archive: action=\"create\""),
			refused.text);
	}

	const testGroup GROUP("compression", {{"readers", readersReadThem}, {"walks", walksFindThem},
		{"rotations", rotationsAreCounted}, {"tars", tarsInEveryFormat}, {"one file", oneFile}, {"damaged tars", damagedTars},
		{"damaged tables", damagedTables}, {"nested archives", nested}, {"secrets", secretsInside},
		{"routes", routes}});
}
