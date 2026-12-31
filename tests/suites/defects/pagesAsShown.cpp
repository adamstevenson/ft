// What ft http shows of a body, without a server: bodies that are not in the charset they name, text that looks like
// markup, JSON sent as a page, and bodies that broke off.
#include "decodedBody.h"
#include "ftReport.h"
#include "httpBodyView.h"
#include "httpReport.h"
#include "testCase.h"

#include <chrono>

namespace {
	const std::string UTF8_PAGE = "text/html; charset=utf-8";
	const std::string HTML = "text/html";
	constexpr httpDisplay SHOWN = {.maxBody = 4000, .maxJson = 4000};

	// All that ft http answers for a body, the notes after it.
	std::string answered(const std::string& type, const std::string& body, const std::string& cut = "") {
		httpResponse response;
		response.url = "http://127.0.0.1/";
		response.status = 200;
		response.reason = "OK";
		response.headers = {{"content-type", type}};
		response.body = body;
		response.cut = cut;
		httpExchange exchange;
		exchange.hops.push_back(response);
		httpRequest request;
		request.url = response.url;
		ftReport::start(true);
		httpReport(request, exchange, SHOWN).write();
		ftReport::finish();
		return ftReport::answerSoFar().output;
	}

	std::string shownText(const std::string& markup) {
		ftReport::start(true);
		ftReport::verdict("shown");
		httpBodyView::write(markup, HTML, SHOWN);
		return text::trimRight(ftReport::answerSoFar().data, "\n");
	}

	void says(testCase& test, const std::string& label, const std::string& answer, const std::string& words) {
		test.check(label, text::contains(answer, words), answer);
	}

	void strayBytes(testCase& test) {
		const std::string damaged = answered("text/plain; charset=utf-8", "caf\xC3\xA9 and \xE2\x82\xAC, \xFF here");
		says(test, "a body with a stray byte is shown", damaged, "café and €, \uFFFD here");
		says(test, "and the byte is told", damaged, "not UTF-8 as it says; 1 stray byte shown as U+FFFD");
		const std::string several = answered("text/plain; charset=UTF8", "\xC3\xA9 \xC3\xA9 \xC3\xA9 \xFF \xE2\x82 .");
		says(test, "several are counted", several, "3 stray bytes shown as U+FFFD");
		const std::string western = answered(UTF8_PAGE, "<p>it\x92s caf\xE9</p>");
		says(test, "one in a legacy charset is read in it", western, "it’s café");
		says(test, "which is told", western, "the body was decoded from CP1252");
		says(test, "a meta tag names UTF-8 as well", answered(HTML, "<meta charset=utf-8><p>caf\xE9</p>"), "café");
		const decodedBody marked = decodedBody::of("\xEF\xBB\xBF" "a \xFF \xFF b", "text/plain; charset=utf-8");
		test.same("a byte order mark is not read as text", marked.text, "a \uFFFD \uFFFD b");
		says(test, "a body whose charset nobody names stays binary", answered("text/plain", "caf\xE9"),
			"binary data, not shown");
		says(test, "and so does one with a NUL", answered("text/plain; charset=utf-8", std::string("a\0\xFF", 3)),
			"binary data, not shown");
		const std::string sound = answered(UTF8_PAGE, "<p>café</p>");
		test.check("a sound body has no note", text::contains(sound, "café") && !text::contains(sound, "note:"), sound);
	}

	void xmlDeclarations(testCase& test) {
		const std::string feed = "<?xml version=\"1.0\" encoding=\"ISO-8859-2\"?><a>\xB1</a>";
		const decodedBody read = decodedBody::of(feed, "application/xml");
		test.same("the charset of an XML declaration is read", read.charset, "iso-8859-2");
		says(test, "and the body in it", read.text, "<a>ą</a>");
		test.same("single quotes do too", decodedBody::of("<?xml version='1.0' encoding='latin1'?>\xE9", "").charset,
			"CP1252");
		test.same("the header comes first", decodedBody::of(feed, "text/xml; charset=windows-1251").charset,
			"windows-1251");
		test.same("the meta tag comes last", decodedBody::of(feed + "<meta charset=windows-1251>", HTML).charset,
			"iso-8859-2");
		test.same("one further on is no declaration", decodedBody::of("<p>" + feed, "").charset, "");
		says(test, "one that names UTF-8 is good for a stray byte",
			decodedBody::of("<?xml version=\"1.0\" encoding=\"UTF-8\"?><a>\xE9</a>", "text/xml").text, "<a>é</a>");
		says(test, "a declaration that can be read is not in UTF-16",
			decodedBody::of("<?xml version=\"1.0\" encoding=\"utf-16\"?><a>\xE9</a>", "text/xml").text, "<a>é</a>");
	}

	void textAndTags(testCase& test) {
		test.same("a < before a blank is text", shownText("<p>if x < 5 and y > 3</p>"), "if x < 5 and y > 3");
		test.same("so is one before a digit", shownText("<p>1 <2 and 3> 2</p>"), "1 <2 and 3> 2");
		test.same("a > in an attribute ends no tag", shownText("<a title=\"a > b\" rel='c > d'>link</a>"), "link");
		test.same("nor does one after blanks", shownText("<a title = \"a > b\">link</a>"), "link");
		test.same("a quote never closed ends with its tag", shownText("<a title=\"open>link</a> after"), "link after");
		test.same("also when another tag has quotes", shownText("<a title=\"open>link</a> <p class=\"x\">after</p>"),
			"link after");
		test.same("a quote outside of a value is none", shownText("<a don't>it</a> isn't <a x=y's>so</a>"),
			"it isn't so");
		test.same("a tag that is not closed is text", shownText("one <b two"), "one <b two");
		const Strings lines = httpBodyView::textLines("<div title=\"a > b\">one < 2</div><p\nclass='>'>two</p>", HTML);
		test.same("the lines of a page are read alike", text::join("|", lines), "one < 2|two");
	}

	void inlineTags(testCase& test) {
		test.same("code keeps its characters together",
			shownText("<code><span>foo</span>.<b>bar</b>()</code>"), "foo.bar()");
		test.same("and so does a formula", shownText("H<sub>2</sub>O, <I class=x>x</I><SUP>2</SUP>, a<wbr/>b"),
			"H2O, x2, ab");
		test.same("other tags part words", shownText("<td>a</td><td>b</td><a>c</a><b-x>d</b-x>e"), "a b c d e");
		test.same("in lines as well", text::join("|", httpBodyView::textLines("<p>a<i>b</i></p><p>c</p>", HTML)), "ab|c");
	}

	void jsonAsPage(testCase& test) {
		const std::string body = " \n{\"html\": \"<b>bold</b> &amp; more\", \"id\": 12345678901234567890}";
		const std::string answer = answered(HTML, body);
		says(test, "JSON sent as a page is laid out", answer, "JSON, sent as text/html");
		says(test, "with its values whole", answer, "\"<b>bold</b> &amp; more\"");
		says(test, "and its numbers", answer, "12345678901234567890");
		test.same("in lines as well", text::join("|", httpBodyView::textLines("[\"<i>\", 1]", HTML)),
			"[|    \"<i>\",|    1|]");
		test.same("what only starts like it is a page", shownText("[draft] <p>text</p>"), "[draft] text");
	}

	void cutBodies(testCase& test) {
		const std::string reason = "the connection closed";
		says(test, "a cut body in a legacy charset keeps its start",
			answered("text/plain; charset=koi8-r", "\x90\xC1\xC2 end", reason), "░аб end");
		says(test, "and its end", answered("text/plain; charset=latin1", "a caf\xE9", reason), "a café");
		says(test, "also one that says UTF-8", answered("text/plain; charset=utf-8", "\xE9t\xE9", reason), "été");
		for(const std::string type : {"text/plain", "text/plain; charset=utf-8", "text/plain; charset=latin1"}) {
			const std::string answer = answered(type, "caf\xC3\xA9 \xE2\x82", reason);
			test.check("UTF-8 cut in a character is text as " + type, text::contains(answer, "café \n")
				&& !text::contains(answer, "note:"), answer);
		}
		const std::string plain = answered("text/plain; charset=utf-8", "cafe \xC3", reason);
		test.check("also where that is its only one", text::contains(plain, "cafe \n") && !text::contains(plain, "note:"),
			plain);
		const std::string damaged = answered("text/plain; charset=utf-8", "\xC3\xA9 \xFF \xE2\x82", reason);
		says(test, "the cut character is no stray byte", damaged, "; 1 stray byte shown");
	}

	void longPages(testCase& test) {
		constexpr int REPEATS = 100000;
		const Strings pages = {text::repeat("<a href=\"x > y\">word</a> <b>b</b>\n", REPEATS),
			text::repeat("<a <a ", REPEATS), text::repeat("<a x=\"", REPEATS) + ">",
			"<x" + text::repeat(" a=\"<b c='>' \"", REPEATS), "<a x=\"" + text::repeat("<a x='>", REPEATS),
			"<img src=\"data:" + text::repeat("0123456789", REPEATS) + "\">"};
		for(const std::string& page : pages) {
			const auto start = std::chrono::steady_clock::now();
			const std::size_t lines = httpBodyView::textLines(page, HTML).size();
			const std::chrono::duration<double> taken = std::chrono::steady_clock::now() - start;
			test.check("a long page is read quickly: " + page.substr(0, 20), taken.count() < 2,
				std::to_string(taken.count()) + " s, " + std::to_string(lines) + " lines");
		}
	}

	const testGroup GROUP("defects", {{"bodies with stray bytes", strayBytes},
		{"the charset of an XML declaration", xmlDeclarations}, {"text that looks like a tag", textAndTags},
		{"tags within a word", inlineTags}, {"JSON sent as a page", jsonAsPage}, {"bodies cut short", cutBodies},
		{"long pages", longPages, company::none}});
}
