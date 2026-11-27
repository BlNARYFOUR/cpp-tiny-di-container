#include "DI/DIContainer.h"
#include "DI/DIModuleRegistry.h"
#include "IGreetingService.h"
#include "GreetingService.h"

namespace {
	void configureGreetings(DIContainer& container)
	{
		container.bind<IGreetingService>().to<GreetingService>();
	}

	const DIModuleRegistrar greetingModule(configureGreetings);
}
