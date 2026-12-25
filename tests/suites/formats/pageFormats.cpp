// What a browser or a reader is shown, markup and styles: what outline lists, and the lines def and show --around read.
#include "formatSamples.h"

const std::vector<formatSamples::sample> formatSamples::PAGES = {
	{"site.css", R"TEXT(@media (min-width: 600px) {
	.card { color: red; }
}

.card,
.panel > a:hover {
	background: url(http://example.com/a.png);
}

:root {
	--gap: 4px;
})TEXT", "1-3 5-8 6-8 10-12", {{".panel", "6-8"}, {"--gap", "11"}}, {{"/background/", "6-8"}}},

	{"site.scss", R"TEXT($gap: 4px;

// Don't stop.
@mixin rounded($size) {
	border-radius: $size;
}

.card {
	&__title {
		margin: $gap;
	}
})TEXT", "4-6 8-12", {{"rounded", "4-6"}, {"$gap", "1"}, {"gap", "1"}}},

	{"page.html", R"TEXT(<!doctype html>
<body>
	<section id="cart">
		<img src="a.png">
		<section>
			<p>Don't</p>
		</section>
		<!-- </section> -->
	</section>
	<app-button @click="() => add('>')" id="add" />
	<script>
		function start() {
			return 1;
		}
	</script>
</body>)TEXT", "2-16 3-9 5-7 10 11-15 12-14", {{"cart", "3-9"}, {"start", "12-14"}, {"add", "10"}}},

	{"feed.xml", R"TEXT(<?xml version="1.0"?>
<catalog>
	<item id="a1">
		<name>One</name>
	</item>
	<item/>
</catalog>)TEXT", "2-7 3-5", {{"a1", "3-5"}, {"name", "4"}}},

	{"guide.md", R"TEXT(# Guide

## Install the tool

```
# not a heading
```

### Notes

text

## Use)TEXT", "1-13 3-11 9-11 13", {{"Install", "3-11"}, {"Notes", "9-11"}}, {{"/^text/", "11-11"}}},

	{"fences.md", R"TEXT(# Top

````
```
# inside four
```
````

~~~ sh
# inside waves
```
~~~

## Real

text
)TEXT", "1-16 14-16", {{"Top", "1-16"}, {"Real", "14-16"}}, {{"/inside waves/", "9-12"}}},

	{"inline.md", R"TEXT(# One

```inline```

## Two

text
)TEXT", "1-7 5-7", {{"One", "1-7"}, {"Two", "5-7"}}},
};

const std::vector<formatSamples::trickySample> formatSamples::TRICKY_PAGES = {
	{"deep.xml", R"TEXT(<?xml version="1.0"?>
<!DOCTYPE a [
<!ENTITY e "<item>">
]>
<!-- it's
<item> -->
<catalog>
	<item id="1"
		title="a > b
		</item>">
		<name>One</name>
		<text><![CDATA[
</item>
]]></text>
		<!-- </item> -->
		plain
	</item>
	<item id="2"/>
	<x:Item>
		some <b>bold</b> words
	</x:Item>
</catalog>)TEXT", {{"1", "8-17"}, {"name", "11"}},
		{{"/xml version/", "1-1"}, {"/<item> -->/", "5-6"}, {"/<catalog/", "7-22"}, {"/id=.1/", "8-17"},
			{"/a > b/", "8-17"}, {"/<name>/", "11-11"}, {"/^<.item>$/", "12-14"}, {"/<!-- <.item>/", "8-17"},
			{"/plain/", "8-17"}, {"/id=.2/", "18-18"}, {"/bold/", "19-21"}}},

	{"deep.html", R"TEXT(<!doctype html>
<html>
<body>
<ul class=list title=it's>
	<li>One
	<li>Two <br> more
	<li><img src="a.png"
		alt="</ul>">
</ul>
<script>
	const html = '</body><div>';
	function draw(n) {
		for(let i=0;i<n;i++) {
			paint(i);
		}
	}
</script>
<div>
	<div>
		inner
	</div>
	outer
</div>
</body>
</html>)TEXT", {{"draw", "12-16"}},
		{{"/Two/", "4-9"}, {"/a.png/", "7-8"}, {"/const html/", "10-17"}, {"/for.let/", "13-15"}, {"/paint/", "13-15"},
			{"/inner/", "19-21"}, {"/outer/", "18-23"}, {"/<body/", "3-24"}}},

	{"generic.vue", R"TEXT(<script lang="ts">
function draw<T>(x: T) {
	return x;
}
async function load(): Promise<string> {
	return '';
}
</script>
)TEXT", {{"draw", "2-4"}, {"load", "5-7"}}, {{"/return x/", "2-4"}}},

	{"icons.scss", R"TEXT(.icon { background: url(//cdn.example.com/a.png); }
.next {
	color: red;
}
)TEXT", {{".icon", "1"}, {".next", "2-4"}}, {}},
};

namespace {
	void pages(testCase& test) {
		formatSamples::check(test, formatSamples::PAGES);
	}

	void textsInPages(testCase& test) {
		formatSamples::check(test, formatSamples::TRICKY_PAGES);
		const programAnswer found = test.ft({"grep", "--block", "plain", "deep.xml"});
		test.check("grep --block gives the element around a line", text::countOf(found.output, "<item") == 1
			&& !found.says("<catalog>") && found.says("title=\"a > b"), found.all());
	}

	const testGroup GROUP("formats", {{"pages", pages}, {"texts in pages", textsInPages}});
}
