// Languages a compiler turns into programs: what outline lists, and the lines def reads.
#include "formatSamples.h"

const std::vector<formatSamples::sample> formatSamples::COMPILED = {
	{"cart.cpp", R"TEXT(#define LIMIT 10

namespace {
	struct point {
		int x;
	};

	std::string named(const std::string& text,
		int width) {
		if(width > 0) return named(text, 0);
		return text;
	}
}

cart::cart(int size)
	: size(size) {
	fill();
}

const std::string& cart::title() const
{
	return name;
}
)TEXT", "1 4-6 8-12 15-18 20-23", {{"named", "8-12"}, {"title", "20-23"}, {"point", "4-6"}, {"LIMIT", "1"}}},

	{"cart.h", R"TEXT(#pragma once
class cart;

class cart : public base {
public:
	explicit cart(int size);
	const std::string& title() const;
	virtual long long total(const std::string& currency,
		bool isGross) const = 0;
};)TEXT", "4-10 6 7 8-9", {{"title", "7"}, {"total", "8-9"}}},

	{"Cart.java", R"TEXT(@Entity
public final class Cart implements Serializable {
	@Override
	public Map<String, Integer> totals(List<String> names)
			throws IOException {
		return new HashMap<>();
	}

	protected Cart(int size) {
	}
})TEXT", "2-11 4-7 9-10", {{"totals", "4-7"}, {"Cart", "2-11"}}},

	{"Cart.cs", R"TEXT(namespace Shop.Models;

public record struct Point(int X, int Y);

public class Cart
{
	public string Name { get; set; }

	public async Task<int> Total<T>(T filter)
	{
		return 1;
	}
}
)TEXT", "1 3 5-13 7 9-12", {{"Point", "3"}, {"Cart", "5-13"}, {"Name", "7"}, {"Total", "9-12"}}},

	{"main.go", R"TEXT(package main

type Cart struct {
	Items []string
}

func (c *Cart) Total() (int, error) {
	pattern := `it's {`
	return len(pattern), nil
}

func main() {
})TEXT", "3-5 7-10 12-13", {{"Cart", "3-5"}, {"Total", "7-10"}, {"main", "12-13"}}},

	{"lib.rs", R"TEXT(pub struct Cart<'a> {
	name: &'a str,
}

impl<'a> Cart<'a> {
	pub fn split(&self, mark: char) -> bool {
		mark == '{' || mark == '\''
	}
}

const LIMIT: u32 = 5;)TEXT", "1-3 5-9 6-8 11", {{"split", "6-8"}, {"Cart", "1-3"}, {"LIMIT", "11"}}},

	{"Cart.kt", R"TEXT(data class Item(val name: String)

class Cart {
	companion object {
		const val LIMIT = 5
	}

	private suspend fun <T> load(name: T): Int {
		val local = 1
		return local
	}
}

fun String.shout() = uppercase())TEXT", "1 3-12 5 8-11 14", {{"load", "8-11"}, {"LIMIT", "5"}, {"shout", "14"}}},

	{"Cart.swift", R"TEXT(@MainActor
public final class Cart: ObservableObject {
	init(name: String) {
		self.name = name
	}

	@discardableResult func total() -> Int {
		return 1
	}
}

extension Cart {
})TEXT", "2-10 3-5 7-9 12-13", {{"total", "7-9"}, {"init", "3-5"}}},
};

const std::vector<formatSamples::trickySample> formatSamples::TRICKY_COMPILED = {
	{"raw.go", R"TEXT(func first() string {
	return `\` + "{"
}
func second() {
}
)TEXT", {{"first", "1-3"}, {"second", "4-5"}}, {}},

	{"Text.java", R"TEXT(class Text {
	String page() {
		return """
			open {
			""";
	}
	int last() {
		return 1;
	}
}
)TEXT", {{"page", "2-6"}, {"last", "7-9"}}, {}},

	{"Text.cs", R"TEXT(class Text {
	string Page() {
		return @"""a"" b";
	}
	int Last() {
		return 1;
	}
}
)TEXT", {{"Page", "2-4"}, {"Last", "5-7"}}, {}},

	{"raw.cpp", R"TEXT(int limit(int x) {
	if(x > 10'000) {
		return u8'{';
	}
	return 0;
}
std::string raw() {
	return R"(a "{ b)" + u8R"x({)"
}
)x";
}
Point::Point(int a, int b)
	: x{a}, y{b}
{
	check();
}
Line::Line()
	: Base<int>{1}, y(2) {
	check({3});
}
int last() {
}
)TEXT", {{"limit", "1-6"}, {"raw", "7-11"}, {"Point", "12-16"}, {"Line", "17-20"}, {"last", "21-22"}},
		{{"/return 0/", "1-6"}, {"/check\\(\\);/", "12-16"}}},

	{"raw.rs", R"TEXT(fn first(p: &str) -> bool {
	p == r"C:\" || p == br#"{"\"#
}
fn second<T>(x: T) -> T
where
    T: Copy,
{
    x
}
fn third() {
}
)TEXT", {{"first", "1-3"}, {"second", "4-9"}, {"third", "10-11"}}, {}},

	{"Paths.cs", R"TEXT(class Paths {
	bool First(string p) {
		if(p == @"C:\") {
			return $@"{p}""{" != @$"\";
		}
		return p == @"one
{";
	}
	bool Second() {
		return """a\""" == "";
	}
}
)TEXT", {{"First", "2-8"}, {"Second", "9-11"}}, {}},

	{"Paths.kt", R"TEXT(fun path(): String {
	return """C:\"""
}
fun next() {
}
)TEXT", {{"path", "1-3"}, {"next", "4-5"}}, {}},

	{"Paths.swift", R"TEXT(func path() -> String {
	return #"a\"{"# + ##"{"#"##
}
func next() {
}
)TEXT", {{"path", "1-3"}, {"next", "4-5"}}, {}},
};

namespace {
	void compiled(testCase& test) {
		formatSamples::check(test, formatSamples::COMPILED);
	}

	void textsInCompiled(testCase& test) {
		formatSamples::check(test, formatSamples::TRICKY_COMPILED);
	}

	const testGroup GROUP("formats", {{"compiled languages", compiled}, {"texts in compiled languages", textsInCompiled}});
}
