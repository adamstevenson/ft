// Declarations whose end is easily missed: quotes, comments and texts that look like the end of one, or hide it.
#include "formatSamples.h"

namespace {
	const std::vector<formatSamples::sample> SHELL = {
		{"cut.sh", R"TEXT(latest() {
	tag="$(grep tag "$1" | cut -d'"' -f4)"
	echo "$tag"
}
plain() {
	tag="$(grep x "$1" | tr -d "'")" # it's
}
nested() {
	echo "a $(echo "b $(echo "{" | tr -d '"')") }"
}
lines() {
	tag="$(
		# don't
		(echo '"')
	)"
}
document() {
	tag="$(cat <<EOF
it's " {
EOF
)"
}
last() {
	echo "\$(" "$((1 << bit))"
}
)TEXT", "1-4 5-7 8-10 11-16 17-22 23-25", {{"latest", "1-4"}, {"document", "17-22"}, {"last", "23-25"}},
			{{"/don.t/", "11-16"}}},

		{"shift.sh", R"TEXT(setBit() {
	mask=$(( 1 << bit | mask ))
}
inner() {
	mask=$(( (1 << bit) | mask ))
}
statement() {
	(( mask = 1 << bit, mask++ ))
}
lines() {
	mask=$((
		1 << bit |
		mask
	))
}
document() {
	text=$(cat <<EOF
it's {
EOF
	)
}
last() {
	echo two
}
)TEXT", "1-3 4-6 7-9 10-15 16-21 22-24", {{"setBit", "1-3"}, {"document", "16-21"}}},
	};

	const std::vector<formatSamples::sample> SQL = {
		{"indented.sql", R"TEXT(DELIMITER //
CREATE PROCEDURE first_one()
  BEGIN
    BEGIN
      SELECT 1;
    END;
  END//

CREATE PROCEDURE second_one()
BEGIN
  SELECT 2;
END//
CREATE PROCEDURE third_one() BEGIN
  SELECT 3;
END//
DELIMITER ;
)TEXT", "2-7 9-12 13-15", {{"first_one", "2-7"}, {"second_one", "9-12"}}, {{"/SELECT 1;/", "2-7"}}},

		{"escape.sql", R"TEXT(CREATE VIEW first_view AS
SELECT * FROM a WHERE b LIKE '10\%' ESCAPE '\';

CREATE TABLE second_table (
  a text DEFAULT 'it\'s;'
);

CREATE VIEW third_view AS
SELECT * FROM a WHERE b LIKE '10|%' escape '\\' AND c = ';';
CREATE TABLE fourth_table (b text DEFAULT 'x');
)TEXT", "1-2 4-6 8-9 10", {{"first_view", "1-2"}, {"third_view", "8-9"}}},

		{"comments.sql", R"TEXT(CREATE TRIGGER t1 AFTER INSERT ON a FOR EACH ROW
BEGIN
  -- begin of the work
  UPDATE b SET c = 1;
  /*
end of the work
  */
  UPDATE b SET d = '
end of the text';
END;
CREATE FUNCTION f() RETURNS INT -- begin with one
RETURN 1;
SELECT 1;
CREATE TABLE t2 (a int);
)TEXT", "1-10 11-12 14", {{"t1", "1-10"}, {"f", "11-12"}}},
	};

	const std::vector<formatSamples::sample> ENDED = {
		{"usage.rb", R"TEXT(class Report
  def usage
    text = <<-EOS
Usage: report [options]
Prints a report.
    EOS
    puts text
    exit 1
  end

  def other
    list << item
    1 <<COUNT
    # cat <<EOS
  end

  def last(out)
    out.puts(<<EOS)
end
EOS
    1
  end
end
)TEXT", "1-23 2-9 11-15 17-22", {{"usage", "2-9"}, {"last", "17-22"}}, {{"/exit 1/", "2-9"}, {"/Prints/", "3-6"}}},

		{"usage.lua", R"TEXT(local function usage()
	print([[
Usage: tool
]])
	return 1
end

--[==[
end ]]
]==]
local function find(text)
	-- it's [[ no text
	return text:find("[[", 1, true) or list[index[1]]
end

local function last()
	local text = [=[
]] end
]=]
end
)TEXT", "1-6 11-14 16-20", {{"usage", "1-6"}, {"last", "16-20"}}, {{"/return 1/", "1-6"}}},
	};

	const std::vector<formatSamples::sample> PERL = {
		{"match.pl", R"TEXT(sub first {
	my ($line) = @_;
	if($line =~ /"/) {
		return 1;
	}
	return 0;
}
sub second {
	return "a" . q{it's};
}
sub third {
	my @parts = split /'/, $_[0]; for my $part (@parts) {
		$part =~ s/"/\//g; $part =~ tr{"}{'}; if($part !~ m#'#) {
			$part = $parts[0] / 2 / 3; if($part) { $part = 'x'; }
		}
	}
}
sub fourth {
	my %point = (y => "{", s => '{'); if(-s "it's") {
		return $point{y} . $point{s} . qq(a (b) ' c); }
	return map {s,',",r} grep { !/'/ } @_;
}
sub y { my $self = shift; return $self->{y} // '{'; }
sub last_one {
	return qw{ a ' b }; }
sub expanded {
	$_[0] =~ s{\{"(\w+)}{
		$1
	}e;
	return $_[0];
}
)TEXT", "1-7 8-10 11-17 18-22 23 24-25 26-31", {{"first", "1-7"}, {"second", "8-10"}, {"fourth", "18-22"}},
			{{"/return 1/", "3-5"}}},
	};

	const std::vector<formatSamples::sample> COLONS = {
		{"colon.js", R"TEXT(function brace(a) {
	switch(a) {
		case 1://{
			return 0;
		case a.b://don't {
			return 2;
		default:// {
			return 1;
	}
}
function page(host) {
	return <a>See http://{host}/a or {scheme}://{host}</a>;
}
function last() {
	return 1;
}
)TEXT", "1-10 11-13 14-16", {{"brace", "1-10"}, {"page", "11-13"}}},

		{"colon.cpp", R"TEXT(int brace(int a) {
	switch(a) {
		case ONE://{
			return 0;
	}
	return 1;
}
int last() {
	return 1;
}
)TEXT", "1-7 8-10", {{"brace", "1-7"}}},
	};

	const std::vector<formatSamples::sample> DOCUMENTS = {
		{"several.yaml", R"TEXT(service:
  name: web
---
items:
- one
-
  two: 2
--- # the last
other:
  name: db
)TEXT", "1-2 4-7 9-10", {{"service", "1-2"}, {"items", "4-7"}, {"other", "9-10"}},
			{{"/name: web/", "1-2"}, {"/name: db/", "9-10"}}},
	};

	const testGroup GROUP("formats", {
		{"texts and shifts in the shell", [](testCase& test) { formatSamples::check(test, SHELL); }},
		{"the end of an SQL statement", [](testCase& test) { formatSamples::check(test, SQL); }},
		{"texts at the edge in Ruby and Lua", [](testCase& test) { formatSamples::check(test, ENDED); }},
		{"patterns and quotes in Perl", [](testCase& test) { formatSamples::check(test, PERL); }},
		{"a comment after a colon", [](testCase& test) { formatSamples::check(test, COLONS); }},
		{"several YAML documents", [](testCase& test) { formatSamples::check(test, DOCUMENTS); }},
	});
}
