#include "callAdvisor.h"
#include "givenPath.h"
#include "givenValue.h"
#include "pastedJson.h"

std::vector<calledWith::call> calledWith::calls(const std::string& tool, const Json& arguments) {
	if(tool != "ft_pipe") return {{tool, arguments}};
	std::vector<call> steps;
	for(Json step : givenValue::list(pastedJson::orDecoded(arguments["steps"]))) {
		const Json name = std::as_const(step)["tool"];
		if(!name.isText()) continue;
		givenValue::lendBase(step, arguments);
		steps.push_back({"ft_" + mcpTool::stepName(name.text()), step});
	}
	return steps;
}

Json::List calledWith::readsIn(const Json& arguments) {
	const Json given = pastedJson::orDecoded(arguments["reads"]);
	if(!given["file"].isNull()) return Json::List{given};
	return givenValue::list(given);
}

Strings calledWith::resolved(const Json::List& named, const Json& arguments) {
	std::string base;
	if(arguments["base"].isText()) base = arguments["base"].text();
	Strings paths;
	for(const Json& name : named) {
		if(!name.isText()) continue;
		if(!name.text().empty()) paths.push_back(givenPath::under(base, name.text()));
	}
	return givenValue::distinct(paths);
}

bool calledWith::isGlob(const std::string& path) {
	return path.find_first_of("*?[") != text::npos;
}
