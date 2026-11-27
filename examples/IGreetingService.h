#ifndef TinyDiExampleIGreetingServiceH
#define TinyDiExampleIGreetingServiceH

#include <string>

class IGreetingService
{
public:
	IGreetingService() = default;
	IGreetingService(const IGreetingService&) = default;
	IGreetingService& operator=(const IGreetingService&) = default;
	IGreetingService(IGreetingService&&) = default;
	IGreetingService& operator=(IGreetingService&&) = default;
	virtual ~IGreetingService() = default;

	virtual void greet(const std::wstring& name) const = 0;
};

#endif
