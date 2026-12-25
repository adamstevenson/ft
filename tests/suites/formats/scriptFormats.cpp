// Languages whose files are run as they are: what outline lists, and the lines def and show --around read.
#include "formatSamples.h"

const std::vector<formatSamples::sample> formatSamples::SCRIPTS = {
	{"shop.php", R"TEXT(<?php
// Don't let this apostrophe open a text.
enum Size: string
{
	case Small = 's';
}

final readonly class Cart
{
	private const string CURRENCY = 'EUR';
	const LIMITS = [
		'low' => 1,
	];

	# It's a comment too.
	public function &items(
		array $filter = []
	): array
	{
		return $filter;
	}

	abstract protected function total(): int;
}

function page() {
	return <<<HTML
	<p>It's { open</p>
	HTML;
}

function last() {
}
)TEXT", "3-6 8-24 10 11-13 16-21 23 26-30 32-33", {{"Size", "3-6"}, {"items", "16-21"}, {"LIMITS", "11-13"},
		{"CURRENCY", "10"}, {"total", "23"}, {"page", "26-30"}}},

	{"app.js", R"TEXT(const fs = require('fs');
const {join, sep} = require('path');

export class Player extends Sprite {
	constructor(scene, {x, y} = {}) {
		super(scene, x, y);
	}

	async load(name) {
		if (name) {
			fs.read(name, function(error) {
				throw error;
			});
		}
	}
}

export default function start({width, height}) {
	return width * height;
}

const area = (a, b) => {
	return a * b;
};

module.exports.helper = function(a) {
	return a;
};)TEXT", "1 2 4-16 5-7 9-15 18-20 22-24 26-28", {{"Player", "4-16"}, {"load", "9-15"}, {"start", "18-20"},
		{"area", "22-24"}, {"helper", "26-28"}, {"fs", "1"}}, {{"/throw error/", "11-13"}}},

	{"types.ts", R"TEXT(export interface Props {
	id: string;
}

export type Size =
	| 'small'
	| 'large';

abstract class Store<T> {
	private items: T[] = [];

	public find(id: string): T | undefined {
		return this.items[0];
	}
})TEXT", "1-3 5-7 9-15 12-14", {{"Props", "1-3"}, {"Size", "5-7"}, {"find", "12-14"}}},

	{"store.py", R"TEXT(LIMITS = [
    1,
]

async def load(
    path,
    mode="r",
):
    """Reads it."""
# A comment at the edge does not end the body.
    return path

class Store:
    def save(self):
        return 1
)TEXT", "5-11 13-15 14-15", {{"load", "5-11"}, {"save", "14-15"}, {"LIMITS", "1-3"}},
		{{"/return 1/", "14-15"}}},

	{"deploy.sh", R"TEXT(#!/bin/bash
# Don't stop here.
build() {
	local name="${1#prefix}"
	cat <<-EOF
		it's { open
	EOF
}

function clean-up
{
	awk '{
		print $1
	}' list
}
)TEXT", "3-8 10-15", {{"build", "3-8"}, {"clean-up", "10-15"}}},

	{"cart.rb", R"TEXT(module Shop
  class Cart
    attr_reader :items

    def self.build(items)
      new(items)
    end

    def empty?
      if @items
        false
      else
        true
      end
    rescue StandardError
      true
    end
  end
end
)TEXT", "1-19 2-18 5-7 9-17", {{"Cart", "2-18"}, {"build", "5-7"}, {"empty?", "9-17"}},
		{{"/new.items/", "5-7"}}},

	{"game.lua", R"TEXT(local function add(a, b)
  return a + b
end

function Player:move(x)
  if x then
    self.x = x
  end
end

M.stop = function()
end)TEXT", "1-3 5-9 11-12", {{"add", "1-3"}, {"move", "5-9"}, {"stop", "11-12"}}},

	{"Report.pm", R"TEXT(package Shop::Report;

# It's fine.
sub total {
	my $count = $#items;
	return $count;
})TEXT", "1 4-7", {{"total", "4-7"}, {"Report", "1"}}},
};

const std::vector<formatSamples::trickySample> formatSamples::TRICKY_SCRIPTS = {
	{"regex.js", R"TEXT(function first(url) {
	if(/^https?:\/\//.test(url)) {
		return url;
	}
	return 'x' + url;
}
function second(s) {
	return s.replace(/\{/g, '(').split(/[/'{]/);
}
function third(s) {
	if(/"/.test(s)) {
		return 1 / 2 / 3;
	}
	const half = s.length / 2; const open = '{'; const rest = half / 4 + '}';
	return x =>
		/'{/.test(x);
}
const fourth = (a) => /{"/.test(a) || typeof /{/ == 'object';
const fifth = (page) => {
	return <Nav to={page} /> || <a href="/x">it</a>;
};
function sixth(items) {
	return `<ul>${items.map((item) => {
		return `<li>It's } ${item.name}</li>`;
	}).join('')}</ul> {`;
}
function seventh() {
})TEXT", {{"first", "1-6"}, {"second", "7-9"}, {"third", "10-17"}, {"fourth", "18"}, {"fifth", "19-21"},
			{"sixth", "22-26"}, {"seventh", "27-28"}},
		{{"/return 1/", "11-13"}, {"/It.s/", "23-25"}, {"/^function seventh/", "27-28"}}},

	{"regex.ts", R"TEXT(function load(s: string): string {
	return s.replace(/[~'!()*{]/g, '');
}
const last = 1;
)TEXT", {{"load", "1-3"}}, {}},

	{"chain.js", R"TEXT(const {a,
	b} =
	load();
const c = b.map((x) => {
	return x;
})
	.filter(Boolean);
const d = a
	? {b}
	: null;
const e = {
	f() {
	},
	g: 1,
};
)TEXT", {{"c", "4-7"}, {"d", "8-10"}, {"e", "11-15"}, {"f", "12-13"}}, {}},

	{"text.js", R"TEXT(const q = `
SELECT {
FROM t`;
const r = 1;
)TEXT", {{"q", "1-3"}, {"r", "4"}}, {}},

	{"text.php", R"TEXT(<?php
class repo {
	const SQL = <<<SQL
SELECT {
SQLITE
SQL;
	const Q = "SELECT
it's
FROM t";
	// a <<<EOT
	public function find() {
		return 1;
	}
}
)TEXT", {{"SQL", "3-6"}, {"Q", "7-9"}, {"find", "11-13"}, {"repo", "2-14"}}, {{"/return 1/", "11-13"}}},

	{"view.php", R"TEXT(<p>Don't have an account? "</p>
<style>
#card {
	color: red;
}
</style>
<?php
function card($user) {
// the page follows ?>
	<p title="<?= $user ?>">Don't have an account?</p>
<?php
}

function footer() {
	return '?>' . "bye";
}
if($user) { ?>
	<b>it's</b>
<?php } ?>
<script>
	// it's <?= 'here' ?>
	function draw() {
		return {"a": <?= $a ?>};
	}
</script>)TEXT", {{"card", "8-12"}, {"footer", "14-16"}, {"draw", "22-24"}},
		{{"/bye/", "14-16"}, {"/<b>it/", "17-19"}, {"/color/", "3-5"}, {"/function draw/", "22-24"}}},

	{"text.py", R"TEXT(def first():
	sql = """
SELECT 'it''s
"""
	note = '"""'  # """
	return sql


def second():
	# one
	# two
	return 2
# three
x = 1)TEXT", {{"first", "1-6"}, {"second", "9-12"}},
		{{"/^SELECT/", "2-4"}, {"/return sql/", "1-6"}, {"/two/", "9-12"}, {"/three/", "13-13"}}},

	{"quotes.sh", R"TEXT(clean() {
	tr -d '\' < "$1"
}
# cat <<EOF
other() {
	echo $'it\'s {'
}
last() {
	echo 'c'
}
)TEXT", {{"clean", "1-3"}, {"other", "5-7"}, {"last", "8-10"}}, {}},

	{"words.jsx", R"TEXT(function view() {
	const a = 1;
	return (
		<div>
			{bad && <p>Don't</p>}
			<i>{name}'s page of 5" {a}</i>
		</div>
	);
}
function second() {
	return'{' + typeof"{";
}
)TEXT", {{"view", "1-9"}, {"second", "10-12"}}, {{"/const a/", "1-9"}}},

	{"arrows.ts", R"TEXT(const sum = ({ a, b }: Pair) =>
	a + b;
const plain = (a: number) =>
	a;
const body = ({ a }) => {
	return a;
}
const after = 1;
)TEXT", {{"sum", "1-2"}, {"plain", "3-4"}, {"body", "5-7"}}, {}},
};

namespace {
	void scripts(testCase& test) {
		formatSamples::check(test, formatSamples::SCRIPTS);
	}

	void textsInScripts(testCase& test) {
		formatSamples::check(test, formatSamples::TRICKY_SCRIPTS);
	}

	const testGroup GROUP("formats", {{"scripts", scripts}, {"texts in scripts", textsInScripts}});
}
