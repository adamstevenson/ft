// Blocks that were cut short or ran on: past parameters in braces, the declarations of a stored program, the word that
// ends a here-document and the alternatives of a preprocessor.
#include "formatSamples.h"

namespace {
	const std::vector<formatSamples::sample> TAKEN_APART = {
		{"parameters.jsx", R"TEXT(function dflt(a, o = {}) {
	return a;
}
export async function load({id, name}, ctx) {
	return id;
}
class View {
	render({a}) {
		return a;
	}
}
function Card({
	title,
	body
}, {
	depth
}) {
	return title;
}
call({a: 1}, function() {
	run();
});
foo({a: {}, b: {
	c: 1
}});
)TEXT", "1-3 4-6 7-11 8-10 12-19", {{"load", "4-6"}, {"Card", "12-19"}},
			{{"/function dflt/", "1-3"}, {"/function load/", "4-6"}, {"/render/", "8-10"}, {"/function Card/", "12-19"},
				{"/title,/", "12-19"}, {"/call/", "20-22"}, {"/run/", "20-22"}, {"/foo/", "23-25"}}},

		{"parameters.tsx", R"TEXT(export function App({a, b}: Props) {
	return a;
}
const Two: React.FC<{x: number}> = ({x}) => {
	return x;
};
)TEXT", "1-3 4-6", {{"App", "1-3"}, {"Two", "4-6"}}, {{"/function App/", "1-3"}, {"/const Two/", "4-6"}}},

		{"caller.h", R"TEXT(template<typename R, typename... A>
class caller<R(A...)>
	: base
{
public:
	using result = R;
	caller() { }
	caller(int a) {
		start(a);
	}
};
)TEXT", "2-11 6", {{"caller", "2-11"}}, {{"/caller\\(\\)/", "7-7"}, {"/start/", "8-10"}}},

		// Only what stands in the parameters belongs to a header, not a block before it in a list nothing closes.
		{"unclosed.c", R"TEXT(#define L (
int f(void) {
  one();
}
int g(void) {
  two();
}
)TEXT", "1 2-4 5-7", {{"f", "2-4"}}, {{"/one/", "2-4"}}},

		{"call.c", R"TEXT(#define BEGIN_CALL(x) call(x,
int f(void) { zero(); }
int g(void) {
  one();
}
int h(void) {
  two();
}
)TEXT", "1 2 3-5 6-8", {}, {{"/zero/", "2-2"}, {"/one/", "2-5"}}},

		{"smile.php", R"TEXT(<p>Sorry :(</p>
<?php
function f() {
	one();
}
function g() {
	two();
}
)TEXT", "3-5 6-8", {}, {{"/one/", "3-5"}}},

		{"branches.rs", R"TEXT(fn a() {
    g(if a {
        one();
    } else {
        two();
    });
}
)TEXT", "1-7", {}, {{"/one/", "2-4"}}},

		{"branches.kt", R"TEXT(fun a() {
    g(if (a) {
        one()
    } else {
        two()
    })
}
)TEXT", "1-7", {}, {{"/one/", "2-4"}}},
	};

	const std::vector<formatSamples::sample> LAMBDAS = {
		{"members.cpp", R"TEXT(Foo::Foo()
	: onEvent([](int a) {
		use(a);
	}), size{0}
	, name{"x"}
{
	body();
}
Bar::Bar()
	: cb{[this]{ run(); }}
	, size{0}
{
	second();
}
Timer::Timer()
	: timer([this] { tick(); update(); })
	, size{0}
{
	third();
}
Deep::Deep()
	: start([a = int{1}](int b) {
		if(b) {
			one();
		}
		if(a) {
			two();
		}
	}), size{0}
{
	fourth();
}
int last() {
}
)TEXT", "1-8 9-14 15-20 21-32 33-34", {{"Foo", "1-8"}, {"Bar", "9-14"}, {"Timer", "15-20"}, {"Deep", "21-32"}},
			{{"/body/", "1-8"}, {"/use/", "2-4"}, {"/second/", "9-14"}, {"/third/", "15-20"}, {"/one/", "23-25"},
				{"/two/", "26-28"}, {"/fourth/", "21-32"}}},

		// The : of a class is not that of a constructor, and its methods hold statements too.
		{"handler.h", R"TEXT(template<typename R, typename... A>
class handler<R(A...)>
	: base
{
public:
	[[nodiscard]] int size() { return 1; }
	handler() {
		start();
	}
};
class after {
	int a;
};
)TEXT", "2-10 11-13", {{"handler", "2-10"}, {"after", "11-13"}}, {{"/start/", "7-9"}, {"/int a;/", "12-12"}}},
	};

	const std::vector<formatSamples::sample> PERL_TEXTS = {
		{"texts.pl", R"TEXT(sub f {
	warn(qq{No header.
I'll continue}) if 1;
	return;
}
sub g {
	my $x = "it's {
not } } closed";
	my $y = 'a
} b';
	later();
}
sub h {
	my ($c, $d) = ($`, $');
	$c =~ s{
		\} # isn't code
	} # nor's this {
	{
		"b";
	}xe;
	return $c =~ m/
		" { # a quote
	/x;
}
sub i {
	my %h = (y => 1, s => 2);#don't
	return q|it's {
}| . qq[
[
}
]
];
}

=pod

I can't say q{ or "so.

=cut

sub j {
	return 1;
}
sub k {
	die \"it's {";
}
sub l {
	s,',\\',g;
	return $1 if(/\G"a/ or # first
		/\G'{/ or /(?!['"])/);
}
sub m {
	return split(m,/,, $_[0]);
}
)TEXT", "1-5 6-12 13-24 25-33 41-43 44-46 47-51 52-54", {{"f", "1-5"}, {"g", "6-12"}, {"h", "13-24"}, {"i", "25-33"},
				{"j", "41-43"}, {"k", "44-46"}, {"l", "47-51"}},
			{{"/return;/", "1-5"}, {"/later/", "6-12"}, {"/return .c/", "13-24"}, {"/return 1/", "41-43"}}},
	};

	const std::vector<formatSamples::sample> PROGRAMS = {
		{"names.sql", R"TEXT(CREATE PROCEDURE p @begin DATE, @end DATE
AS
BEGIN
	SELECT 1;
	SELECT [case], [end] FROM t;
END
GO
CREATE PROCEDURE q()
BEGIN
	IF 1 THEN
		SELECT t.case, t.b FROM t;
	END IF;
	SELECT 2;
END;
CREATE PROCEDURE r AS
BEGIN
	DECLARE @case INT = 1;
	SELECT @case;
END;
CREATE FUNCTION s() RETURNS INT AS
BEGIN
	SELECT ARRAY[CASE a
	WHEN 1 THEN 2
END];
	RETURN 1;
END;
CREATE TABLE u (a int);
)TEXT", "1-6 8-14 15-19 20-26 27", {{"p", "1-6"}, {"q", "8-14"}, {"r", "15-19"}, {"s", "20-26"}},
			{{"/SELECT 1/", "1-6"}, {"/SELECT 2/", "8-14"}, {"/TABLE u/", "27-27"}}},

		{"lines.sql", R"TEXT(CREATE PROCEDURE one1() BEGIN SELECT 1; SELECT 2; END;
CREATE TABLE t (a int);
CREATE TRIGGER g AFTER INSERT ON t BEGIN UPDATE t SET a = CASE a WHEN 1 THEN 2 END; END;
CREATE TABLE u (a int);
CREATE PROCEDURE two2() BEGIN BEGIN SELECT 1; END;
	SELECT 2;
END;
CREATE VIEW v AS SELECT 1;
)TEXT", "1 2 3 4 5-7 8", {{"one1", "1"}, {"g", "3"}, {"two2", "5-7"}},
			{{"/one1/", "1-1"}, {"/TABLE t/", "2-2"}, {"/SELECT 2;$/", "5-7"}, {"/VIEW/", "8-8"}}},

		{"oracle.sql", R"TEXT(CREATE PROCEDURE p1 IS
  x NUMBER;
BEGIN
  NULL;
END p1;
/
CREATE PROCEDURE p2 IS
  PROCEDURE inner1 IS
    y NUMBER;
  BEGIN
    NULL;
  END inner1;
BEGIN
  inner1;
END p2;
/
CREATE OR REPLACE
FUNCTION f1 (a IN NUMBER) RETURN NUMBER AS
  CURSOR c IS SELECT 1 FROM dual;
  e_bad EXCEPTION;
  BEGIN
    RETURN a;
  END f1;
/
CREATE TABLE after1 (a int);
CREATE FUNCTION f2 RETURN NUMBER IS b tab%ROWTYPE;
PROCEDURE flat IS
BEGIN
NULL;
END;
BEGIN
RETURN 1;
END;
CREATE TRIGGER tr BEFORE INSERT ON t FOR EACH ROW
DECLARE
  n NUMBER;
BEGIN
  n := 1;
END;
/
CREATE VIEW last1 AS SELECT 1 AS a FROM t;
)TEXT", "1-5 7-15 25 26-33 34-39 41", {{"p1", "1-5"}, {"p2", "7-15"}, {"f2", "26-33"}, {"tr", "34-39"}},
			{{"/x NUMBER/", "1-5"}, {"/y NUMBER/", "7-15"}, {"/RETURN a/", "17-23"}, {"/after1/", "25-25"}}},

		{"package.sql", R"TEXT(CREATE OR REPLACE PACKAGE k AS
  n NUMBER := 1;
  PROCEDURE a;
  FUNCTION b RETURN NUMBER;
END k;
/
CREATE OR REPLACE PACKAGE BODY k AS
  PROCEDURE a IS BEGIN NULL; END a;
  FUNCTION b RETURN NUMBER IS
    v NUMBER;
  BEGIN
    RETURN CASE v
      WHEN 1 THEN 2
    END;
  END b;
END k;
/
CREATE TABLE t (a int);
)TEXT", "18", {}, {{"/PROCEDURE a;/", "1-5"}, {"/v NUMBER/", "7-16"}, {"/TABLE t/", "18-18"}}},

		{"batches.sql", R"TEXT(CREATE PROCEDURE lone AS SELECT 1
GO
CREATE PROCEDURE plain
AS
SELECT name AS
 alias FROM t
go 2
CREATE VIEW w AS SELECT 1
GO
CREATE TABLE x (a int)
GO
CREATE PROCEDURE broken AS SELECT CASE a
GO
CREATE PROCEDURE ended AS
BEGIN
SELECT 1;
END
CREATE TABLE z (a int)
)TEXT", "1 3-6 8 10 12 14-17 18", {{"lone", "1"}, {"plain", "3-6"}, {"w", "8"}, {"ended", "14-17"}}},

		{"cases.sql", R"TEXT(CREATE PROCEDURE lefty()
BEGIN
SELECT CASE a
WHEN 1 THEN 2
END;
CASE a
WHEN 1 THEN SELECT 1;
END CASE;
END;
CREATE FUNCTION f() RETURNS INT AS $$ SELECT 1; $$ LANGUAGE sql;
CREATE FUNCTION g() RETURNS INT RETURN 1;
CREATE TABLE y (a int);
)TEXT", "1-9 10 11 12", {{"lefty", "1-9"}, {"f", "10"}}, {{"/WHEN 1 THEN 2/", "1-9"}}},
	};

	const std::vector<formatSamples::sample> HERE_DOCUMENTS = {
		{"usage.sh", R"TEXT(usage() {
	cat <<END
END users: don't {
	END
END
}
next() {
	cat <<"!" <<-'E 2'
don't {
E 2
!
E 2 {
	E 2
}
spelled() {
	cat <<'END-OF-TEXT'
END
it's {
END-OF-TEXT
}
nested() {
	text="$(cat <<EOF
it's {
EOF)"
}
last() {
	cat <<EOF-1; echo "$1"
EOF
it's {
EOF-1
}
)TEXT", "1-6 7-14 15-20 21-25 26-31", {{"usage", "1-6"}, {"next", "7-14"}, {"last", "26-31"}}},

		{"mail.pl", R"TEXT(sub one {
	print <<EOT;
 EOT it's {
EOT and {
EOT
	return 1;
}
sub two {
	print <<~"END TEXT", <<EOT;
	END {
	END TEXT
 EOT {
EOT
}
sub three {
	return 3;
}
)TEXT", "1-7 8-14 15-17", {{"one", "1-7"}, {"two", "8-14"}}},

		{"documented.pm", R"TEXT(sub one {
	return 1;
}

=head1 SYNOPSIS

    print <<'EOT';
    Passed: %s
    EOT

=cut

sub two {
	my $x = <<EOT;
=head1 it's {
EOT
	return 2;
}
)TEXT", "1-3 13-18", {{"one", "1-3"}, {"two", "13-18"}}, {{"/return 1/", "1-3"}, {"/return 2/", "13-18"}}},

		{"lonely.pm", R"TEXT(=item A list of ( words

=cut

sub one {
	return 1;
}

sub two {
	return 2;
}
)TEXT", "5-7 9-11", {{"one", "5-7"}}, {{"/return 1/", "1-7"}, {"/return 2/", "1-11"}}},

		{"substituted.sh", R"TEXT(usage() {
  msg=$(cat <<EOF
it's {
EOF)
  echo
}
main() {
  cat <<EOF
EOF)
it's {
EOF
}
longer() {
  msg=$(
    cat <<EOF
it's {
EOF)
}
)TEXT", "1-6 7-12 13-18", {{"usage", "1-6"}, {"main", "7-12"}, {"longer", "13-18"}}},

		{"example.pm", R"TEXT(=head1 X, which isn't code

  sub ex {
    print <<'E';
  hi
  E
  }

=cut

sub real {
  print <<E;
=head1 Y
E
}

  sub further {
    print <<E;
  E
E
  }
)TEXT", "3-7 11-15 17-21", {{"ex", "3-7"}, {"real", "11-15"}, {"further", "17-21"}}},

		{"spaced.rb", R"TEXT(def one
  puts <<~"E F", <<-'G H'
def
  E F
def
  G H
end
def two
  1
end
)TEXT", "1-7 8-10", {{"one", "1-7"}, {"two", "8-10"}}},

		{"mail.rb", R"TEXT(class Mail
  def one
    puts(<<END)
END of it if do
  END
def
END
  end

  def two
    puts <<~'A-B', <<-C
def
      A-B
def
      C
  end
end
)TEXT", "1-17 2-8 10-16", {{"one", "2-8"}, {"two", "10-16"}}},

		{"mail.php", R"TEXT(<?php
function one() {
	return f(<<<EOT
		EOTS {
		EOT, 1);
}
function two() {
	return 2;
}
)TEXT", "2-6 7-9", {{"one", "2-6"}}},
	};

	const std::vector<formatSamples::sample> ALTERNATIVES = {
		{"alternatives.c", R"TEXT(int one(int a) {
#ifdef A
	if(a) {
#else
	if(!a) {
#endif
		a++;
	}
	return a;
}
#if defined(A)
int two(int a) {
#elif defined(B)
int two(int a, int b) {
	while(b) {
		b--;
	}
#else
int two() {
#  if C
	if(1) {
#  else
	if(2) {
#  endif
	}
#endif
	return 2;
}
/*
#else
*/
int last(void) {
	return 3;
}
int opened(void) {
#if A

#elif B
	if(1) {
#else
	if(2) {
		if(3) {
#endif
		return 4;
#if B
	}
#endif
}
#ifdef A
#define LISTED(a, b) a = b,
#else
#define LISTED(a, b) enum { \
	a
#endif
int after;
)TEXT", "1-10 12-28 14-28 19-28 32-34 35-48 50 52-53", {{"one", "1-10"}, {"last", "32-34"}, {"opened", "35-48"}},
			{{"/a\\+\\+/", "3-8"}, {"/return a/", "1-10"}, {"/b--/", "15-17"}, {"/return 2/", "12-28"},
				{"/return 3/", "32-34"}, {"/return 4/", "39-46"}, {"/int opened/", "35-48"}}},

		{"flags.h", R"TEXT(#define FIRST 1 /* the first
   of { them */
#define SECOND 2 /* one line */
#define THIRD \
   3 /* over
   three */
int after;
)TEXT", "1-2 3 4-6", {{"FIRST", "1-2"}, {"SECOND", "3"}, {"THIRD", "4-6"}}},
	};

	const testGroup GROUP("formats", {
		{"parameters taken apart", [](testCase& test) { formatSamples::check(test, TAKEN_APART); }},
		{"lambdas among the members of a constructor", [](testCase& test) { formatSamples::check(test, LAMBDAS); }},
		{"Perl's texts over several lines", [](testCase& test) { formatSamples::check(test, PERL_TEXTS); }},
		{"ends of stored programs", [](testCase& test) { formatSamples::check(test, PROGRAMS); }},
		{"ends of here-documents", [](testCase& test) { formatSamples::check(test, HERE_DOCUMENTS); }},
		{"alternatives of a preprocessor", [](testCase& test) { formatSamples::check(test, ALTERNATIVES); }},
	});
}
