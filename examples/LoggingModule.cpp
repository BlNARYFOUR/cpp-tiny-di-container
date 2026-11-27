#include "DI/DIContainer.h"
#include "DI/DIModuleRegistry.h"
#include "ILogger.h"
#include "ConsoleLogger.h"

namespace {
	void configureLogging(DIContainer& container)
	{
		container.bind<ILogger>().to<ConsoleLogger>().asSingleton();
	}

	const DIModuleRegistrar loggingModule(configureLogging);
}
