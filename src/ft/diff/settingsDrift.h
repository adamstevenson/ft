#pragma once
#include "text.h"

#include <string>

// A config file read after one of the same name in another folder, compared setting by setting as ft diff compares
// them, so a value that differs is not left to the eye.
class settingsDrift {
public:
	// Whether path is named as a config file ft diff compares by key.
	static bool namesConfig(const std::string& path);
	// The note after a read of path when a file of its name in another folder, among shownBefore, holds other
	// settings; nothing otherwise.
	static void writeNote(const std::string& path, const Strings& shownBefore);
};
