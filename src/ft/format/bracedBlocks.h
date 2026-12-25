#pragma once
#include "blockStyle.h"
#include "codeReader.h"

#include <utility>

// Blocks between { and }.
class bracedBlocks : public blockStyle {
public:
	explicit bracedBlocks(codeLexis lexis) : lexis(std::move(lexis)) {}

	std::vector<lineBlock> openedAtEach(const lineViews& lines, const std::vector<std::size_t>& starts) const override;
	std::vector<lineSpan> all(const lineViews& lines) const override;
	const codeLexis* language() const override { return &lexis; }

private:
	codeLexis lexis;
};
