#ifndef TinyDiExampleGreetingServiceH
#define TinyDiExampleGreetingServiceH

#include "ILogger.h"
#include "IGreetingService.h"
#include <memory>
#include <string>
#include <utility>

class GreetingService final : public IGreetingService
{
public:
	explicit GreetingService(std::shared_ptr<ILogger> logger)
		: logger(std::move(logger))
	{
	}

	void greet(const std::wstring& name) const override
	{
		logger->log(L"Hello, " + name + L"!");
	}

private:
	std::shared_ptr<ILogger> logger;
};

#endif
