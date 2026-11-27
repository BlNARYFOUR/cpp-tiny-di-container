#ifndef TinyDiExampleConsoleLoggerH
#define TinyDiExampleConsoleLoggerH

#include "ILogger.h"
#include <iostream>
#include <string>

class ConsoleLogger final : public ILogger
{
public:
	void log(const std::wstring& message) const override
	{
		std::wcout << L"[info] " << message << L'\n';
	}
};

#endif
