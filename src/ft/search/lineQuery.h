#pragma once

class lineFilter;
class lineMatcher;

// Which lines a call counts: those its patterns match and its filter keeps. Both must outlive it.
struct lineQuery {
	const lineMatcher& matcher;
	const lineFilter& filter;
};
