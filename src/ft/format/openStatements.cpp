#include "openStatements.h"

#include "regex.h"
#include "sqlCreate.h"

#include <algorithm>

namespace {
	// Where a word starts that is no part of a name such as @begin, t.case, #end or [end].
	const std::string WORD_START = "(?<![@.$#\\w])(?<!\\[(?=\\w{1,20}\\]))";
	// What follows a begin that starts a transaction and opens no block.
	const std::string TRANSACTION = "(?!\\s*;|\\s+(?:tran|transaction|work|deferred|immediate|exclusive"
		"|concurrent|isolation|read|not\\s+deferrable)\\b)";
	// What follows an end that closes no block.
	const std::string OTHER_END = "(?!\\s+(?:if|loop|while|repeat|for|conversation)\\b)";
	const std::string BEGIN_WORD = "~" + WORD_START + "begin\\b" + TRANSACTION + "~i";
	// One on a line of its own, as its end is then. That of an if, a loop or T-SQL's begin try is not the program's.
	const std::string BEGIN_LINE = "~^\\s*begin\\b(?!\\s+(?:try|catch)\\b)~i";
	const std::string CONTROL_LINE = "~^\\s*(?:if|else|while)\\b~i";
	const std::string NESTED_PROGRAM = "~^\\s*(?:procedure|function)\\b~i";
	// A line after which the procedure or function is what the statement creates.
	const std::string UNFINISHED_CREATE = "~^\\s*(?:create|alter)\\s+" + sqlCreate::OPTIONS + "$~i";
	const std::string PROGRAM_END = "~^\\s*end\\b(?!\\s+case\\b)" + OTHER_END + "~i";
	// The words that open and close blocks: the first group is there for one that opens.
	const std::string BLOCK_WORD = "~" + WORD_START + "(?:(begin\\b" + TRANSACTION + ")|end\\b" + OTHER_END
		+ "(?:\\s+case\\b)?|(case)\\b)~i";
	const std::string DELIMITER = "~^\\s*delimiter\\b~i";
	// The lines at which T-SQL's clients and Oracle's send what stands above.
	const std::string BATCH_END = "~^\\s*(?:go(?:\\s+\\d+)?|/)\\s*$~i";
	// mysqldump writes parts of a statement as /*!50003 ... */.
	const std::string VERSION_MARK = "~/\\*!\\d*|\\*/~";
	// The start of a statement in which begin opens a block.
	const std::string BLOCK_STATEMENT = "~^\\s*(?:(?:begin|declare|do|if|while)\\b|(?:create|alter)\\s+"
		+ sqlCreate::OPTIONS + "(?:procedure|proc|function|trigger|event|package)\\b)~i";
	// The end of a header after which Oracle has declarations and other databases a statement or a text.
	const std::string HEADER_END = "~" + WORD_START + "(?:is|as)\\s*$|^\\s*declare\\s*$~i";
	const std::string HEADER_WORD = "~" + WORD_START + "(?:is|as)\\b~i";
	// A declaration: a word for one, or a name before its type.
	const std::string DECLARATION = "(?:(?:procedure|function|cursor|type|subtype|pragma)\\b"
		"|(?!(?:select|insert|update|delete|merge|with|set|exec|execute|return|begin|declare|if|while|for|print"
		"|truncate|drop|create|alter|call|language|external|null|values|table|throw|raiserror|use|waitfor|open|fetch|close|goto"
		"|commit|rollback|save|grant|revoke|deny|kill|dbcc|backup|restore|bulk|enable|disable|replace|end)\\b)"
		"[a-z][\\w$#]*\\s+(?!(?:from|for|where|join|on|left|right|inner|order|group|and|or)\\b)[a-z])";
	const std::string DECLARATION_LINE = "~^\\s*" + DECLARATION + "~i";
	const std::string DECLARATION_AFTER_HEADER = "~^\\s*(?:(?:create|alter)\\s+" + sqlCreate::OPTIONS
		+ ")?(?:procedure|proc|function|package)\\b.*?" + WORD_START + "(?:is|as)\\s+" + DECLARATION + "~i";
	// Enough for all that stands before the kind of thing a statement creates.
	constexpr std::size_t STATEMENT_START = 500;
	// None stands so deep. Past that many all readings of a text are alike again, and one goes on for all.
	constexpr std::size_t MOST_NESTED = 10;
	constexpr long long MOST_CASES = 15;

	bool mayOpenBlock(const std::string& start) {
		return regex::matches(BLOCK_STATEMENT, regex::replace(VERSION_MARK, " ", start));
	}

	// Whether the block that begins there also ends on the line.
	bool isWholeBlock(std::string_view code) {
		long long open = 0;
		for(const regex::match& word : regex::all(BLOCK_WORD, code)) {
			if(word.has(1) || word.has(2)) {
				open++;
			} else {
				open--;
			}
			if(open == 0) return true;
		}
		return false;
	}

	// How many CASE are open after a line, before which so many were.
	long long casesAfter(const std::string& code, long long cases) {
		for(const regex::match& word : regex::all(BLOCK_WORD, code)) {
			if(word.has(2) && cases < MOST_CASES) cases++;
			if(!word.has(1) && !word.has(2) && cases > 0) cases--;
		}
		return cases;
	}
}

void openStatements::open(codeReader& reader, std::size_t place) {
	const std::size_t first = (*found)[place].first;
	if(regex::matches(DELIMITER, (*lines)[first])) return;
	begun.push_back({place, parentheses, ""});
	readLine(reader, first);
}

void openStatements::readLine(codeReader& reader, std::size_t index) {
	const std::string_view line = (*lines)[index];
	// The line with spaces for its texts and comments, which may hold a begin or an end of their own.
	std::string code(line.size(), ' ');
	char ending = '\0';
	reader.readLine(line, [&](char character, std::size_t place) {
		ending = character;
		code[place] = character;
		if(character == '(') parentheses++;
		if(character == ')') parentheses--;
	});
	if(ending == '\0') return readStarts(line);
	if(parentheses <= 0 && regex::matches(BATCH_END, code)) return endAll();
	const std::string_view before = (*lines)[lastCode];
	lastCode = index;
	readStarts(line);
	readDeclarations(code, before);
	readBegin(code, before);
	readEnd(code);
	if(ending == ';') endAtSemicolon();
}

void openStatements::readDeclarations(const std::string& code, std::string_view before) {
	const bool haveBegun = (awaitsDeclarations && regex::matches(DECLARATION_LINE, code))
		|| (nested.empty() && regex::matches(DECLARATION_AFTER_HEADER, code));
	awaitsDeclarations = false;
	if(haveBegun) {
		for(const std::size_t place : takePossiblePrograms()) declaring.emplace(indentOf(place), place);
	}
	readNested(code, before);
	if(nested.empty()) awaitsDeclarations = regex::matches(HEADER_END, code);
}

void openStatements::readNested(const std::string& code, std::string_view before) {
	using stage = nestedProgram::stage;
	if(regex::matches(NESTED_PROGRAM, code)) {
		const bool isCreated = regex::matches(UNFINISHED_CREATE, std::string(before) + " ");
		if(!isCreated) nested.emplace_back();
		if(nested.size() > MOST_NESTED) nested.pop_front();
	}
	if(nested.empty() || nested.back().reached != stage::ANNOUNCED) return;
	if(regex::matches(HEADER_WORD, code)) nested.back().reached = stage::DECLARED;
}

void openStatements::readBegin(const std::string& code, std::string_view before) {
	const std::optional<regex::match> word = regex::first(BEGIN_WORD, code);
	if(!word) return;
	const bool isWhole = isWholeBlock(std::string_view(code).substr(static_cast<std::size_t>(word->offset())));
	const bool isNested = !nested.empty() && nested.back().reached != nestedProgram::stage::BEGUN;
	std::size_t indent = 0;
	const bool isOwn = !isNested && regex::matches(BEGIN_LINE, code) && !regex::matches(CONTROL_LINE, before);
	if(isOwn) indent = lineShape::indentOf(code);
	std::vector<std::size_t> opened = takePossiblePrograms();
	if(nested.empty()) {
		const std::vector<std::size_t> declared = takeDeclaring();
		opened.insert(opened.end(), declared.begin(), declared.end());
	}
	if(isWhole) {
		if(isNested) nested.pop_back();
		for(const std::size_t place : opened) end(place);
		return;
	}
	if(isNested) nested.back() = {nestedProgram::stage::BEGUN, lineShape::indentOf(code)};
	openPrograms(opened, indent);
}

// An end further in belongs to a block inside the program's.
void openStatements::readEnd(const std::string& code) {
	const bool closesCase = cases > 0;
	cases = casesAfter(code, cases);
	if(closesCase || !regex::matches(PROGRAM_END, code)) return;
	const std::size_t indent = lineShape::indentOf(code);
	endFurtherIn(programs, indent);
	// Without a begin it was no program, but a procedure of another language.
	while(!nested.empty() && nested.back().reached != nestedProgram::stage::BEGUN) nested.pop_back();
	if(nested.empty()) {
		endFurtherIn(declaring, indent);
	} else if(indent <= nested.back().indent) {
		nested.pop_back();
	}
}

void openStatements::readStarts(std::string_view line) {
	for(begunStatement& statement : begun) statement.start.append(line.substr(0, STATEMENT_START)).append(" ");
	std::erase_if(begun, [this](const begunStatement& statement) {
		if(statement.start.size() <= STATEMENT_START) return false;
		if(mayOpenBlock(statement.start)) {
			possiblePrograms.emplace(statement.parentheses, statement.place);
		} else {
			plain.emplace(statement.parentheses, statement.place);
		}
		return true;
	});
}

std::vector<std::size_t> openStatements::takePossiblePrograms() {
	std::vector<std::size_t> places;
	for(const auto& [depth, place] : possiblePrograms) places.push_back(place);
	possiblePrograms.clear();
	std::erase_if(begun, [&places](const begunStatement& statement) {
		if(!mayOpenBlock(statement.start)) return false;
		places.push_back(statement.place);
		return true;
	});
	return places;
}

std::vector<std::size_t> openStatements::takeDeclaring() {
	std::vector<std::size_t> places;
	for(const auto& [indent, place] : declaring) places.push_back(place);
	declaring.clear();
	return places;
}

void openStatements::openPrograms(const std::vector<std::size_t>& places, std::size_t indent) {
	for(const std::size_t place : places) programs.emplace(std::max(indent, indentOf(place)), place);
}

std::size_t openStatements::indentOf(std::size_t place) const {
	return lineShape::indentOf((*lines)[(*found)[place].first]);
}

void openStatements::endAtSemicolon() {
	if(!nested.empty() && nested.back().reached == nestedProgram::stage::ANNOUNCED) nested.pop_back();
	std::erase_if(begun, [this](const begunStatement& statement) {
		if(statement.parentheses < parentheses) return false;
		end(statement.place);
		return true;
	});
	endFrom(plain);
	endFrom(possiblePrograms);
}

void openStatements::endFrom(placesByDepth& statements) {
	const auto ended = statements.lower_bound(parentheses);
	for(auto statement = ended; statement != statements.end(); ++statement) end(statement->second);
	statements.erase(ended, statements.end());
}

void openStatements::endFurtherIn(placesByIndent& statements, std::size_t indent) {
	const auto ended = statements.lower_bound(indent);
	for(auto statement = ended; statement != statements.end(); ++statement) end(statement->second);
	statements.erase(ended, statements.end());
}

void openStatements::end(std::size_t place) {
	lineBlock& statement = (*found)[place];
	statement.last = std::max(statement.first, lastCode);
}

void openStatements::endText() {
	for(const begunStatement& statement : begun) end(statement.place);
	for(const placesByDepth* statements : {&plain, &possiblePrograms}) {
		for(const auto& [depth, place] : *statements) end(place);
	}
	for(const placesByIndent* statements : {&declaring, &programs}) {
		for(const auto& [indent, place] : *statements) end(place);
	}
}

void openStatements::endAll() {
	endText();
	begun.clear();
	plain.clear();
	possiblePrograms.clear();
	declaring.clear();
	programs.clear();
}

void openStatements::join(const openStatements& other) {
	const long long shift = parentheses - other.parentheses;
	for(const begunStatement& statement : other.begun) {
		begun.push_back({statement.place, statement.parentheses + shift, statement.start});
	}
	for(const auto& [depth, place] : other.plain) plain.emplace(depth + shift, place);
	for(const auto& [depth, place] : other.possiblePrograms) possiblePrograms.emplace(depth + shift, place);
	declaring.insert(other.declaring.begin(), other.declaring.end());
	programs.insert(other.programs.begin(), other.programs.end());
}
