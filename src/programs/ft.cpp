// ft: file tool, search/replace, line surgery and inspection for project files. ft-full is the same program
// with the libraries that are slow to load (fullProgram.h).
#include "ftApp.h"
#include "process.h"

int main(int count, char** values) {
	process::begin(values[0]);
	return console::finish("ft", ftApp::main(Strings(values + 1, values + count)));
}
