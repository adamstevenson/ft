// What a search of logs says beside its matches: near misses, other units, zones and fields, and ids that go on.
#include "testArchives.h"
#include "testCase.h"

#include <map>

namespace {
	const std::string DURATION = "took (\\d+)ms";
	const std::string NEAR_MISS = "but not the whole pattern";

	bool isSilentOf(const programAnswer& answer, const std::string& words) {
		return answer.exit == 0 && !answer.says(words);
	}

	// Twenty lines, eight of them with the duration in seconds.
	std::string payments() {
		const std::map<int, std::string> inSeconds = {{2, "0.47"}, {3, "1.73"}, {5, "2.15"}, {8, "0.91"}, {11, "1.05"},
			{14, "0.66"}, {17, "1.40"}, {20, "0.88"}};
		std::string log;
		for(int line = 1; line <= 20; line++) {
			std::string took = std::to_string(100 + line * 37) + "ms";
			if(inSeconds.contains(line)) took = inSeconds.at(line) + "s";
			log += text::format("[28/Nov/2026:01:%02d:27.830 +0100] INFO  req=req-%06x charge ok took %s\n", line,
				static_cast<unsigned>(0x60925e + line), took.c_str());
		}
		return log;
	}

	void nearMisses(testCase& test) {
		const std::string log = "logs/payments/payments.log";
		const std::string note = "; 8 more lines hold \"took \" but not the whole pattern, e.g. " + log
			+ ":2 \"… took 0.47s\"; widen the pattern to take them";
		test.write(log, payments());
		const programAnswer found = test.ft({"grep", DURATION, log});
		test.check("grep names on its verdict the lines that hold the pattern's literal but fail it, with the first of them",
			found.exit == 0 && text::contains(found.verdict(), note), found.all());
		const programAnswer tallied = test.ft({"tally", "--pattern", DURATION, log});
		test.check("tally names the same lines on its verdict, placed by file and line", tallied.exit == 0
			&& text::contains(tallied.verdict(), note), tallied.all());
		const programAnswer measured = test.ft({"stats", "--pattern", DURATION, log});
		test.check("stats names the same lines on its verdict, before its max", measured.exit == 0
			&& text::contains(measured.verdict(), note), measured.all());
		const programAnswer none = test.ft({"grep", "took (\\d+)us", log});
		test.check("grep that matched nothing gives the literal lines as a clause of its sentence", none.exit == 2
			&& text::contains(none.verdict(), "; 20 lines hold \"took \" but not the whole pattern, e.g. " + log
				+ ":1 \"… took 137ms\"; widen the pattern to take them"), none.all());
		const programAnswer unnamed = test.ft({"grep", "(\\d+)ms", log});
		test.check("grep with no literal of three characters outside a group has no literal note",
			isSilentOf(unnamed, NEAR_MISS), unnamed.all());
		const programAnswer fixed = test.ft({"grep", "-F", "ok took 1", log});
		test.check("a fixed grep has no literal note", isSilentOf(fixed, NEAR_MISS), fixed.all());
	}

	void fewNearMisses(testCase& test) {
		std::string log;
		for(int line = 1; line <= 40; line++) {
			log += "req=" + std::to_string(line) + " took " + std::to_string(100 + line) + "ms\n";
		}
		test.write("few.log", log + "req=41 took 0.5s\nreq=42 took 0.6s\nreq=43 took 0.7s\n");
		const programAnswer few = test.ft({"grep", DURATION, "few.log"});
		test.check("grep stays silent when the near misses are under a tenth of the matches", isSilentOf(few, NEAR_MISS),
			few.all());
		test.write("two.log", "req=1 took 100ms\nreq=2 took 120ms\nreq=3 took 0.5s\nreq=4 took 0.6s\n");
		const programAnswer two = test.ft({"grep", DURATION, "two.log"});
		test.check("grep stays silent on fewer than three near misses", isSilentOf(two, NEAR_MISS), two.all());
	}

	void otherUnits(testCase& test) {
		test.write("logs/units.log", "req=a took 1980ms\nreq=b took 0.47s\nreq=c took 61ms\nreq=d took 2.15s\n"
			"req=e took 1.2s\nreq=f took 900ms\n");
		const programAnswer mixed = test.ft({"grep", DURATION, "logs/units.log"});
		test.check("grep whose near misses write the duration in another unit gives the largest and smallest in ms",
			mixed.exit == 0 && text::contains(mixed.verdict(), "; the duration after \"took \" is written in 2 units (ms, s): "
				"in ms the largest is 2150 (2.15s, logs/units.log:4) and the smallest 61 (61ms, logs/units.log:3)"),
			mixed.all());
		test.write("logs/one-unit.log", "req=a took 120ms\nreq=b took 130ms\nreq=c took 140ms\n");
		const programAnswer single = test.ft({"grep", "took (\\d+)us", "logs/one-unit.log"});
		test.check("grep says nothing of units when every duration is in one unit", !single.says("units ("), single.all());
	}

	// The log of today and three older ones, of which only the packed ones hold what is searched for beside it.
	void writeGateway(testCase& test) {
		const std::string timeout = "T02:10:00Z ERROR E_LOCK_TIMEOUT ledger\n";
		test.write("logs/gateway/app.log",
			"2026-11-29T02:00:00Z INFO  boot complete\n" + text::repeat("2026-11-29" + timeout, 4));
		test.write("logs/gateway/app.log.1", text::repeat("2026-11-28" + timeout, 2));
		test.write("logs/gateway/app.log.2.gz", testArchives::gzip("2026-11-27" + timeout
			+ "2026-11-27T03:00:00Z WARN  switched upstream to orders-b:8443\n"));
		test.write("logs/gateway/app.log.3.gz", testArchives::gzip("2026-11-26" + timeout));
	}

	const std::string LEFT_OUT =
		"logs/gateway/ also holds app.log.2.gz, app.log.3.gz, older rotations of app.log not searched";

	void rotationsLeftOut(testCase& test) {
		writeGateway(test);
		const std::string today = "logs/gateway/app.log";
		const std::string yesterday = "logs/gateway/app.log.1";
		const programAnswer found = test.ft({"grep", "E_LOCK_TIMEOUT", today, yesterday});
		test.check("grep of two named logs gives the older rotations left out on its verdict, with their matches and the sum",
			found.exit == 0 && text::contains(found.verdict(), "; " + LEFT_OUT + " (2 more matching lines,"
				" 8 with the 6 found here); ft_grep reads .gz, so name them or pass logs/gateway/app.log*"), found.all());
		const programAnswer none = test.ft({"grep", "switched upstream", today, yesterday});
		test.check("grep that matched nothing in the named logs gives the rotations as a clause", none.exit == 2
			&& text::contains(none.verdict(), "; " + LEFT_OUT + " (1 more matching line); ft_grep reads .gz"), none.all());
		const programAnswer tallied = test.ft({"tally", "--pattern", "(E_LOCK_TIMEOUT)", today, yesterday});
		test.check("tally notes the rotations left out, naming itself", tallied.exit == 0 && text::isOneOf(LEFT_OUT
			+ " (2 more matching lines); ft_tally reads .gz, so name them or pass logs/gateway/app.log*", tallied.notes()),
			tallied.all());
		const programAnswer shown = test.ft({"show", today});
		test.check("show names the rotations of the log it read", shown.exit == 0 && text::isOneOf(
			"logs/gateway/ also holds app.log.1, app.log.2.gz, app.log.3.gz, older rotations of app.log not shown;"
			" ft_show reads .gz, so name them", shown.notes()), shown.all());
		const programAnswer both = test.ft({"show", "--listed", yesterday, today});
		test.check("show leaves out the rotations read in the same call", both.exit == 0
			&& both.says("note: logs/gateway/ also holds app.log.2.gz, app.log.3.gz, older rotations of app.log not shown"),
			both.all());
		test.check("and says which is older and where the earliest error of them all is",
			both.says("note: oldest first: app.log.1, app.log; the earliest ERROR in these 2 files is"
				" logs/gateway/app.log.1:1 at 2026-11-28T02:10:00Z"), both.all());
	}

	void noRotationsLeftOut(testCase& test) {
		const std::string note = "older rotations";
		writeGateway(test);
		const programAnswer folder = test.ft({"grep", "-r", "E_LOCK_TIMEOUT", "logs/gateway"});
		test.check("grep of the folder has no rotation note", isSilentOf(folder, note), folder.all());
		const programAnswer glob = test.ft({"grep", "E_LOCK_TIMEOUT", "logs/gateway/app.log*"});
		test.check("grep of a glob that takes every rotation has no rotation note", isSilentOf(glob, note), glob.all());
		const programAnswer unmatched = test.ft({"grep", "boot complete", "logs/gateway/app.log", "logs/gateway/app.log.1"});
		test.check("grep has no rotation note when the rotations hold no match", isSilentOf(unmatched, note),
			unmatched.all());
		test.write("docs/chapter.1", "the ledger opens\n");
		test.write("docs/chapter.2", "the ledger closes\n");
		const programAnswer chapters = test.ft({"grep", "ledger", "docs/chapter.1"});
		test.check("grep has no rotation note for numbered files with no log beside them", isSilentOf(chapters, note),
			chapters.all());
	}

	// One request traced through three services' logs, each stamped in its own host's zone: the order that counts is the
	// UTC one, not the order of the stamps as written.
	void severalZones(testCase& test) {
		test.write("trace/gateway.log", "2026-11-29T02:18:41.789Z INFO req=req-7f3a91 accepted\n"
			"2026-11-29T02:18:43.129Z INFO req=req-7f3a91 done\n2026-11-29T02:19:00.000Z INFO req=req-0b1c2d accepted\n");
		test.write("trace/orders.jsonl", "{\"ts\":\"2026-11-28T21:18:43.889-05:00\",\"req\":\"req-7f3a91\"}\n");
		test.write("trace/payments.log", "[29/Nov/2026:03:18:42.739 +0100] INFO req=req-7f3a91 charged\n"
			"[29/Nov/2026:03:18:46.789 +0100] INFO req=req-7f3a91b charged\n");
		const programAnswer traced = test.ft(
			{"grep", "req-7f3a91", "trace/gateway.log", "trace/orders.jsonl", "trace/payments.log"});
		test.check("grep across logs in several zones orders the whole-word matches in UTC on its verdict", traced.exit == 0
			&& text::contains(traced.verdict(), "; the whole-word matches' times are in 3 zones (Z, -05:00, +0100): in UTC the "
				"earliest is trace/gateway.log:1 at 2026-11-29 02:18:41.789Z and the latest trace/orders.jsonl:1 at "
				"2026-11-29 02:18:43.889Z, 2100 ms apart"), traced.all());
		const programAnswer single = test.ft({"grep", "req-0b1c2d|req-7f3a91 done", "trace/gateway.log"});
		test.check("grep whose matches share one zone says nothing of zones", isSilentOf(single, "zones"), single.all());
	}

	void dayZero(testCase& test) {
		test.write("zones.log", "2026-01-00T10:00:00Z word\n2026-01-05T10:00:00+02:00 word\n");
		const programAnswer found = test.ft({"grep", "word", "zones.log"});
		test.answers("both lines match", found, 0, "2 matching lines");
		test.check("a day 0 is no time to compare", !found.says("zones ("), found.verdict());
	}

	// A search for one request's id also matches another's that goes on after it.
	void longerWords(testCase& test) {
		test.write("logs/trace.log", "02:18:41 INFO  req=req-7f3a91 POST /api/checkout accepted\n"
			"02:18:43 INFO  req=req-7f3a91 POST /api/checkout 200\n03:18:42 INFO  req=req-7f3a91 charge ok took 770ms\n"
			"03:18:46 INFO  req=req-7f3a91b charge ok took 640ms\n");
		const std::string inside = "; 1 of 4 matches is inside a longer word (req-7f3a91b, logs/trace.log:4); ";
		const programAnswer found = test.ft({"grep", "req-7f3a91", "logs/trace.log"});
		test.check("grep names on its verdict the match inside a longer word, with the word and where it is", found.exit == 0
			&& text::contains(found.verdict(), inside + "word=true keeps whole words only"), found.all());
		const programAnswer tallied = test.ft({"tally", "--pattern", "req-7f3a91", "logs/trace.log"});
		test.check("tally names it on its verdict, with the pattern that keeps whole words", tallied.exit == 0
			&& text::contains(tallied.verdict(), inside + "pattern=\"\\breq-7f3a91\\b\" keeps whole words only"), tallied.all());
		test.write("logs/pair.log", "03:18:42 INFO  req=req-7f3a91 charge ok\n03:18:46 INFO  req=req-7f3a91b charge ok\n");
		const programAnswer pair = test.ft({"grep", "req-7f3a91", "logs/pair.log"});
		test.check("an id beside its one look-alike, half the matches, is named too",
			text::contains(pair.verdict(), "1 of 2 matches is inside a longer word (req-7f3a91b"), pair.all());
		const programAnswer whole = test.ft({"grep", "-w", "req-7f3a91", "logs/trace.log"});
		test.check("grep with word=true has no longer-word note", text::startsWith(whole.output, "3 matching lines")
			&& isSilentOf(whole, "longer word"), whole.all());
		const programAnswer prefix = test.ft({"grep", "req-7f3a9", "logs/trace.log"});
		test.check("grep stays silent when most matches sit inside longer words, as a prefix search means",
			isSilentOf(prefix, "longer word"), prefix.all());
		const programAnswer pattern = test.ft({"grep", "req-7f3a9.", "logs/trace.log"});
		test.check("grep stays silent for a pattern with regex metacharacters", isSilentOf(pattern, "longer word"),
			pattern.all());
		const programAnswer word = test.ft({"grep", "POST", "logs/trace.log"});
		test.check("grep stays silent for a word with no digit, dash or underscore", isSilentOf(word, "longer word"),
			word.all());
	}

	void stampedRecords(testCase& test) {
		test.write("records.log", "2026-11-27T10:00:01 ERROR E_UPSTREAM_5XX upstream failed\n"
			"2026-11-27T10:00:02 INFO retry scheduled\n2026-11-27T10:00:03 WARN E_LOCK_TIMEOUT cleared\n");
		const programAnswer found = test.ft({"grep", "ERROR.*E_LOCK_TIMEOUT", "records.log"});
		test.check("lines that each open with a stamp of one shape are records, never one match wrapped over lines",
			!text::contains(found.all(), "several lines"), found.all());
		std::string stamps;
		for(int minute = 0; minute < 60; minute++) stamps += text::format("{\"ts\":\"2026-11-27T10:%02d:07\"}\n", minute);
		test.write("stamps.jsonl", stamps);
		const programAnswer distinct = test.ft({"grep", "-o", "\"ts\":\"([^\"]+)", "stamps.jsonl"});
		test.check("a group whose every value is distinct says it counts nothing and how to group",
			distinct.says("all 60 values are distinct, so nothing is counted: capture a shorter part"), distinct.all());
	}

	// 300 requests, over the 50 matching lines that are the least to get a summary of a group.
	std::string accessLog() {
		std::string log;
		for(int line = 0; line < 300; line++) {
			int status = 200;
			int bytes = 1200 + line;
			if(line % 6 == 0) status = 503;
			if(line % 5 == 0) bytes = 512;
			log += text::format("10.0.0.%d - - [27/Nov/2026:10:%02d:%02d +0000] \"GET /a HTTP/1.1\" %d %d\n", line % 7,
				line / 60, line % 60, status, bytes);
		}
		return log;
	}

	void accessLogFields(testCase& test) {
		const std::string mixed = "so it mixes fields: where=<field>>=N";
		test.write("access.log", accessLog());
		const programAnswer groups = test.ft({"grep", "-o", "^(\\S+).*\\s(5\\d{2})\\b", "access.log"});
		test.check("a capture group that lands in two access-log fields says so and names where= by field",
			groups.says("group 2 landed in ") && groups.says(mixed), groups.all());
		test.check("-o of a pattern with several groups says that one was kept",
			groups.says("note: only_matching kept group 1 alone of the pattern's 2;"), groups.all());
		const programAnswer whole = test.ft({"grep", " 5\\d\\d\\b", "access.log"});
		test.check("a whole match that lands in two access-log fields says so on the verdict",
			text::contains(whole.verdict(), "; the match landed in ") && text::contains(whole.verdict(), mixed), whole.all());
		const programAnswer single = test.ft({"grep", "-o", "\" (\\d{3}) ", "access.log"});
		test.check("a group that keeps to one field says nothing of fields", !single.says("landed in"), single.all());
	}

	void levels(testCase& test) {
		test.write("app.log", "2026-01-01T00:00:01Z ERROR E_LOCK a\n2026-01-01T00:00:02Z INFO  cleared E_LOCK\n"
			"2026-01-01T00:00:03Z ERROR E_LOCK b\n2026-01-01T00:00:04Z ERROR other\n");
		const programAnswer mixed = test.ft({"grep", "E_LOCK", "app.log"});
		test.check("grep counts the matches of a log by level",
			text::contains(mixed.verdict(), "; by level: 2 ERROR, 1 INFO"), mixed.all());
		const programAnswer single = test.ft({"grep", "ERROR", "app.log"});
		test.check("and says nothing of levels when all are at one", !single.says("by level"), single.output);
	}

	void declarationsOnly(testCase& test) {
		test.write("a.py", "def one():\n    pass\n\n# text\n\ndef two():\n    pass\n\ndef three():\n    return one()\n");
		const programAnswer declarations = test.ft({"grep", "^def ", "a.py"});
		test.check("grep names ft_outline when every match is a declaration",
			declarations.says("note: each match is where a declaration starts; ft_outline file=a.py gives the lines each one "
				"covers"), declarations.all());
		const programAnswer calls = test.ft({"grep", "one|two|three", "a.py"});
		test.check("and does not when one is a call", !calls.says("ft_outline"), calls.all());
	}

	const testGroup GROUP("hints", {{"near misses of a pattern", nearMisses}, {"few near misses", fewNearMisses},
		{"durations in other units", otherUnits}, {"rotations left out", rotationsLeftOut},
		{"no rotations left out", noRotationsLeftOut}, {"times in several zones", severalZones},
		{"a day 0 in a log", dayZero},
		{"matches in longer words", longerWords}, {"records with stamps", stampedRecords},
		{"fields of an access log", accessLogFields}, {"levels of a log", levels},
		{"declarations only", declarationsOnly}});
}
