// ft grep on long lines: a hit costs a window around it, not the whole line of a minified bundle.
#include "answerWords.h"
#include "encoding.h"
#include "testCase.h"

namespace {
	using namespace answerWords;

	// A needle between so many x and as many y.
	std::string needleAmid(long long bytes) {
		return text::repeat("x", bytes) + "needle" + text::repeat("y", bytes);
	}

	std::string windowOf(long long bytes) {
		return "…" + needleAmid(bytes) + "…";
	}

	void longLine(testCase& test) {
		test.write("clip.txt", needleAmid(5000) + "\n");
		const programAnswer usual = test.ft({"grep", "needle", "clip.txt"});
		test.check("grep clips a long line with no flag at all", usual.output.size() < 700 && usual.says("[clipped 9KB]"),
			usual.all());
		test.check("the default window is 200 bytes either side", usual.says(windowOf(200)), usual.all());

		const programAnswer narrow = test.ft({"grep", "--clip", "10", "needle", "clip.txt"});
		test.check("grep --clip keeps the match plus N bytes either side", narrow.says(windowOf(10)), narrow.all());
		test.check("grep --clip cuts the printed line down to the window", narrow.output.size() < 200, narrow.all());
		test.check("grep --clip reports what it dropped instead of tagging an anchor", narrow.says("[clipped 10KB]")
			&& !narrow.says("[unique]"), narrow.all());
		const programAnswer whole = test.ft({"grep", "--clip", "0", "needle", "clip.txt"});
		test.check("grep --clip 0 opts out and prints the whole line", whole.output.size() > 10000 && !whole.says("[clipped"),
			whole.all());
	}

	void linesLeftWhole(testCase& test) {
		// A clipped line is no anchor, so the cut has to save more than one window.
		test.write("near.txt", needleAmid(300) + "\n");
		const programAnswer near = test.ft({"grep", "needle", "near.txt"});
		test.check("a line that would shed less than one window prints whole, an anchor",
			near.says(needleAmid(300) + "\n"), near.all());
		test.write("fits.txt", "a needle here\n");
		const programAnswer fits = test.ft({"grep", "--clip", "50", "needle", "fits.txt"});
		test.check("grep --clip leaves a line that already fits whole", fits.says("\n1:a needle here\n"), fits.all());
	}

	void windows(testCase& test) {
		test.write("many.txt", "needle" + text::repeat("z", 200) + "needle\n");
		const programAnswer many = test.ft({"grep", "--clip", "5", "needle", "many.txt"});
		test.check("grep --clip gives every match on the line its own window", text::countOf(many.output, "needle") == 2
			&& many.says(" … "), many.all());
		test.write("accents.txt", text::repeat("é", 50) + "needle" + text::repeat("é", 50) + "\n");
		const programAnswer accents = test.ft({"grep", "--clip", "5", "needle", "accents.txt"});
		test.check("grep --clip never splits a multibyte character", encoding::isUtf8(accents.output), accents.all());
		test.write("context.txt", text::repeat("p", 300) + "\nneedle\n");
		const programAnswer context = test.ft({"grep", "-C", "1", "--clip", "10", "needle", "context.txt"});
		test.check("grep --clip trims context lines to the same budget", context.says(text::repeat("p", 20) + "…")
			&& !context.says(text::repeat("p", 25)), context.all());
	}

	const testGroup GROUP("unit", {{"grep clips a long line", longLine}, {"grep leaves short lines whole", linesLeftWhole},
		{"grep windows on a long line", windows}});
}
