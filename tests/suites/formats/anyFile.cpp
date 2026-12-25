// What holds for files of any format: one that no format claims, one known by how it begins, and very long ones.
#include "blockResolver.h"
#include "fileFormats.h"
#include "formatSamples.h"
#include "regex.h"

#include <numeric>

namespace {
	void plainText(testCase& test) {
		formatSamples::check(test, std::vector<formatSamples::sample>{
			{"notes.txt", "one\nfunction plain() {\ntwo\n\nthree\n", "2", {{"plain", "1-3"}}},
		});
	}

	// A file without an extension is known by how it begins.
	void namelessScripts(testCase& test) {
		const formatSamples::spans scripts = {
			{"#!/usr/bin/env ruby\ndef go\n  1\nend\n", "2-4"},
			{"#!/usr/bin/python3\ndef go():\n    pass\n", "2-3"},
			{"<?php\nfunction go() {\n}\n", "2-3"},
			{"#!/bin/sh\ngo() {\n\ttrue\n}\n", "2-4"},
			{"#!/usr/bin/env node\nfunction go() {\n}\n", "2-3"},
		};
		for(const auto& [script, span] : scripts) {
			test.write("script", script);
			const programAnswer read = test.ft({"def", "go", "script"});
			test.check("def in a script known by " + text::split("\n", script)[0], formatSamples::definedSpan(read) == span,
				read.all());
		}
	}

	// A long run of comments is read once.
	void longComments(testCase& test) {
		const std::vector<std::pair<std::string, std::string>> commentSigns = {
			{"runs.rb", "#"}, {"runs.lua", "--"}, {"runs.py", "#"}};
		for(const auto& [name, sign] : commentSigns) {
			test.write(name, text::repeat(sign + " note\n", 40000) + "x = 1\n");
			const programAnswer shown = test.ft({"show", "--around", "/^x/", name});
			test.same(name + ": --around finds the line below 40,000 lines of comment", shown.exit, 0);
			test.inTime("in under a second", shown, 1);
		}
	}

	// ft index reads every program's source, and only those.
	void indexOfPrograms(testCase& test) {
		formatSamples::writeAll(test);
		const programAnswer index = test.ft({"index", "."});
		for(const std::string row : {"main.go:7: func (c *Cart) Total()", "cart.rb:2: class Cart", "deploy.sh:3: build()",
			"lib.rs:6: pub fn split"}) {
			test.check("index lists " + row, index.says(row), index.output);
		}
		test.check("index leaves out pages, data and settings",
			!regex::matches("~^[\\w/.]+\\.(?:md|css|html|sql|yaml|ini|toml|tf):~m", index.output), index.output);
	}

	// The blocks opened at every line, asked for at once, are those asked for one by one.
	void checkOpenedAtOnce(testCase& test, const std::string& name, const std::string& content) {
		const lineViews lines = blockResolver::linesOf(content);
		const blockStyle& blocks = fileFormats::of(name, content).blocks();
		if(!blocks.isKnown()) return;
		std::vector<std::size_t> starts(lines.size());
		std::iota(starts.begin(), starts.end(), 0);
		Strings atOnce;
		for(const lineBlock& body : blocks.openedAtEach(lines, starts)) {
			atOnce.push_back(std::to_string(body.first) + "-" + std::to_string(body.last));
		}
		Strings alone;
		for(const std::size_t start : starts) {
			const lineBlock body = blocks.openedAt(lines, start);
			alone.push_back(std::to_string(body.first) + "-" + std::to_string(body.last));
		}
		test.same("the blocks of " + name + " asked for at once", atOnce, alone);
	}

	void blocksAtOnce(testCase& test) {
		for(const auto* samples : {&formatSamples::SCRIPTS, &formatSamples::COMPILED, &formatSamples::PAGES,
			&formatSamples::DATA, &formatSamples::SERVERS}) {
			for(const formatSamples::sample& each : *samples) checkOpenedAtOnce(test, each.name, each.content);
		}
		for(const auto* samples : {&formatSamples::TRICKY_SCRIPTS, &formatSamples::TRICKY_COMPILED,
			&formatSamples::TRICKY_PAGES, &formatSamples::TRICKY_DATA, &formatSamples::TRICKY_SERVERS}) {
			for(const formatSamples::trickySample& each : *samples) checkOpenedAtOnce(test, each.name, each.content);
		}
	}

	void minifiedLine(testCase& test) {
		test.write("app.min.js", "function packed() {" + text::repeat("a();", 5000) + "}\n");
		const programAnswer outline = test.ft({"outline", "app.min.js"});
		test.check("outline cuts a minified line", outline.output.size() < 1000 && outline.says("function packed()"),
			outline.output);
	}

	const testGroup GROUP("formats", {{"plain text", plainText}, {"scripts without an extension", namelessScripts},
		{"long runs of comments", longComments}, {"an index of programs", indexOfPrograms},
		{"a minified line", minifiedLine}, {"blocks asked for at once", blocksAtOnce}});
}
