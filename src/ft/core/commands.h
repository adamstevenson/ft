#pragma once
#include "ftCommand.h"

#include <memory>

// Makes each command. A command's class is known only to the .cpp that defines its function here.
namespace commands {
	using Made = std::unique_ptr<ftCommand>;

	Made archive();
	Made batch();
	Made chmod();
	Made cp();
	Made cron();
	Made decode();
	Made def();
	Made df();
	Made diff();
	Made dns();
	Made du();
	Made encoding();
	Made env();
	Made find();
	Made gitStatus();
	Made grep();
	Made hash();
	Made http();
	Made index();
	Made json();
	Made kill();
	Made limits();
	Made link();
	Made ls();
	Made mem();
	Made mkdir();
	Made mv();
	Made outline();
	Made port();
	Made ps();
	Made reach();
	Made replace();
	Made rereplace();
	Made rm();
	Made schema();
	Made secrets();
	Made service();
	Made setlines();
	Made show();
	Made snapshot();
	Made stat();
	Made stats();
	Made sys();
	Made table();
	Made tail();
	Made tally();
	Made test();
	Made time();
	Made tls();
	Made tmp();
	Made tools();
	Made wait();
	Made whoami();
	Made write();
}
