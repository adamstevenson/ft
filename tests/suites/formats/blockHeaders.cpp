// The block around a line begins with the header of what the { opens, wherever that { stands.
#include "formatSamples.h"

namespace {
	const std::vector<formatSamples::trickySample> SAMPLES = {
		{"allman.php", R"TEXT(<?php
#[Entity]
class Page
	extends Base
{
	private int $size = 1;

	public function load(string $path): int
	{
		$wanted = 1;
		return $wanted;
	}

	#[Route('/')]
	public function save(
		string $path,
		int $mode
	): int
	{
		if($mode)
		{
			$saved = 1;
		}
		$handlers = [
			'a' => 1,
			'b' => function()
			{
				$handled = 1;
			},
		];
		switch($mode)
		{
			case 1:
			{
				$first = 1;
			}
		}
		$bare = 0;
		{
			$inside = 1;
		}
	}
}
)TEXT", {}, {{"wanted", "8-12"}, {"size", "6-6"}, {"function load", "8-12"}, {"saved", "20-23"}, {"mode = |bare", "15-42"},
			{"handled", "26-29"}, {"first", "34-36"}, {"inside", "39-41"}, {"class Page", "3-43"}}},

		{"inline.php", R"TEXT(<?php
class Page {
	public function save(
		string $path,
		int $mode
	): int {
		$saved = 1;
	}

	private function read(string $path,
		int $mode) {
		if($mode &&
			$path) {
			$read = 1;
		}
	}
}
)TEXT", {}, {{"saved", "3-8"}, {"read = ", "12-15"}, {"function read", "10-16"}, {"string .path,$", "3-8"}}},

		{"total.cpp", R"TEXT(#include <string>
#define TWICE(a) a a
int total(int a)
{
	return a;
}

struct point
{
	point(int a,
		int b)
		: x(a),
		y{b}
	{
		reset();
	}
};

int values[][2] =
{
	{1, 2},
	{3, 4}
};
)TEXT", {}, {{"return a", "3-6"}, {"reset", "10-16"}, {"3, 4", "22-22"}}},

		{"card.js", R"TEXT(function Card({
	title,
	body
}) {
	const shown = title;
	load(function() {
		first();
	}).then(function(value) {
		second();
	});
	const add = (
		a,
		b
	) => {
		return a + b;
	};
	const value = call(shown,
	{
		key: 1
	});
}
const after = 1
function next()
{
	third();
}
)TEXT", {}, {{"shown = ", "1-21"}, {"first", "6-8"}, {"second", "8-10"}, {"a . b", "11-16"}, {"key", "18-20"},
			{"third", "23-26"}}},

		{"list.jsx", R"TEXT(function List({items}) {
	return (
		<ul>
			<li/>
			{items.map(function(item) {
				const first = item;
				return <li
					onClick={() => {
						pressed();
					}}/>;
			})}
		</ul>
	);
}
)TEXT", {}, {{"first", "5-11"}, {"pressed", "8-10"}, {"return .$", "1-14"}}},

		{"Kinds.java", R"TEXT(@Deprecated
public enum Kinds
	implements Named {
	ONE,
	TWO {
		int size() {
			return 2;
		}
	};

	@Override
	public void run(int kind)
		throws Failure
	{
		switch(kind) {
			case 1:
				if(kind > 0) {
					check();
				}
		}
	}
}
)TEXT", {}, {{"return 2", "6-8"}, {"check", "17-19"}, {"switch", "15-20"}, {"throws", "12-21"}}},

		{"bounds.rs", R"TEXT(fn load<T>(value: T) -> T
where
    T: Copy,
{
    value
}
)TEXT", {}, {{"^    value", "1-6"}}},

		{"group.sh", R"TEXT(echo one
{
	echo two
}
function clean-up
{
	echo three
}
other()
{
	echo four
}
)TEXT", {}, {{"two", "2-4"}, {"three", "5-8"}, {"four", "9-12"}}},

		{"page.css", R"TEXT(.a,
.b
{
	color: red;
}
#card
{
	color: blue;
}
)TEXT", {}, {{"red", "1-5"}, {"blue", "6-9"}}},
	};

	void headers(testCase& test) {
		formatSamples::check(test, SAMPLES);
	}

	void searchedBlocks(testCase& test) {
		test.write("one.php", "<?php\nclass One\n{\n\tpublic function load()\n\t{\n\t\t$wanted = 1;\n\t}\n}\n");
		test.same("grep --block prints the header too", test.ft({"grep", "--block", "wanted = ", "one.php"}).lines(),
			Strings{"1 block around the matches in one.php", "4-\tpublic function load()", "5-\t{", "6:\t\t$wanted = 1;",
				"7-\t}"});
	}

	const testGroup GROUP("formats", {{"headers of blocks", headers}, {"headers of blocks found", searchedBlocks}});
}
