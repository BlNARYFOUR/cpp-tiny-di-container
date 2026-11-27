#ifndef TinyDiExampleILoggerH
#define TinyDiExampleILoggerH

#include <string>

class ILogger
{
public:
	ILogger() = default;
	ILogger(const ILogger&) = default;
	ILogger& operator=(const ILogger&) = default;
	ILogger(ILogger&&) = default;
	ILogger& operator=(ILogger&&) = default;
	virtual ~ILogger() = default;

	virtual void log(const std::wstring& message) const = 0;
};

#endif
