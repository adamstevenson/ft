// Data, settings and SQL: what outline lists, and the lines def and show --around read.
#include "formatSamples.h"

const std::vector<formatSamples::sample> formatSamples::DATA = {
	{"package.json", R"TEXT({
	"name": "shop",
	"scripts": {
		"test": "a { b"
	},
	"private": true
})TEXT", "", {{"scripts", "3-5"}, {"name", "2"}, {"private", "6"}}},

	{"compose.yaml", R"TEXT(version: "3"
services:
  web:
    image: nginx
    ports:
      - "80:80"
  db:
    image: mysql
steps:
- name: one
  run: a
- name: two)TEXT", "1 2-8 3-6 7-8 9-12", {{"web", "3-6"}, {"steps", "9-12"}, {"ports", "5-6"}},
		{{"/image: mysql/", "7-8"}, {"/^version/", "1-1"}}},

	{"app.ini", R"TEXT(; It's a comment
[mail]
host = smtp
port = 25

[log "main"]
level = 1)TEXT", "2-4 6-7", {{"mail", "2-4"}, {"port", "4"}, {"main", "6-7"}}},

	{".env.local", R"TEXT(API_KEY=abc
export HOST=db
)TEXT", "", {{"API_KEY", "1"}, {"HOST", "2"}}},

	{"app.properties", R"TEXT(server.port=80
server.name: web
)TEXT", "", {{"server.name", "2"}}},

	{"web.service", R"TEXT([Unit]
Description=Web

[Service]
ExecStart=/bin/web
)TEXT", "1-2 4-5", {{"Service", "4-5"}}},

	{"pyproject.toml", R"TEXT([project]
name = "shop"
dependencies = [
	"requests",
]

[[tool.mypy.overrides]]
module = "a")TEXT", "1-5 7-8", {{"project", "1-5"}, {"dependencies", "3-5"}, {"overrides", "7-8"}}},

	{"schema.sql", R"TEXT(-- It's the schema; it has a table.
CREATE TABLE IF NOT EXISTS `shop`.`orders` (
	id INT NOT NULL,
	note VARCHAR(10) DEFAULT ';'
);

create or replace view totals as
select 1;

DELIMITER //
CREATE DEFINER=`a`@`b` PROCEDURE refresh()
BEGIN
	IF 1 THEN
		SELECT 1;
	END IF;
END //)TEXT", "2-5 7-8 11-16", {{"orders", "2-5"}, {"totals", "7-8"}, {"refresh", "11-16"}},
		{{"/note VARCHAR/", "2-5"}}},
};

const std::vector<formatSamples::trickySample> formatSamples::TRICKY_DATA = {
	{"begin.sql", R"TEXT(BEGIN TRANSACTION;
INSERT INTO posts VALUES (1, 'let us begin here');
CREATE TABLE one (
	id INT,
	begin INT
);
CREATE TABLE two (
	note INT
);
COMMIT;
CREATE OR REPLACE
	FUNCTION three() RETURNS INT
BEGIN
	SELECT 1;
END;
/*!50003 CREATE*/ /*!50017 DEFINER=`a`@`b`*/ /*!50003 TRIGGER four AFTER INSERT ON one FOR EACH ROW BEGIN
	SELECT 2;
END */;
IF 1 = 1
BEGIN
	SELECT 3;
END
SELECT 4;)TEXT", {{"one", "3-6"}, {"two", "7-9"}},
		{{"/id INT/", "3-6"}, {"/begin here/", "2-2"}, {"/^BEGIN TR/", "1-1"}, {"/note/", "7-9"}, {"/SELECT 1/", "11-15"},
			{"/SELECT 2/", "16-18"}, {"/SELECT 3/", "19-22"}}},

	{"dollars.sql", R"TEXT(create function f() returns int as $$
select 1;
select 2;
$$ language sql;
create function g() returns int as $body$
begin
	perform 'it''s; $1';
end;
$body$ language plpgsql;
DO $$ BEGIN PERFORM 1; END $$;
create table after (
	id int
);
)TEXT", {{"f", "1-4"}, {"g", "5-9"}, {"after", "11-13"}},
		{{"/select 2/", "1-4"}, {"/perform 'it/", "5-9"}, {"/PERFORM 1/", "10-10"}}},

	{"delimiter.sql", R"TEXT(DELIMITER $$
CREATE PROCEDURE one()
BEGIN
	SELECT 1;
END$$
CREATE PROCEDURE two()
BEGIN
	SELECT 2;
END$$
DELIMITER ;
)TEXT", {{"one", "2-5"}, {"two", "6-9"}}, {}},
};

namespace {
	void data(testCase& test) {
		formatSamples::check(test, formatSamples::DATA);
	}

	void textsInData(testCase& test) {
		formatSamples::check(test, formatSamples::TRICKY_DATA);
	}

	const testGroup GROUP("formats", {{"data", data}, {"texts in data", textsInData}});
}
