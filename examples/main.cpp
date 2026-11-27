#include "DI/CompositionRoot.h"
#include "IGreetingService.h"
#include <cstdlib>
#include <exception>
#include <iostream>

int main()
{
	try {
		const auto greetingService = appInjector().resolveUnique<IGreetingService>();
		greetingService->greet(L"dependency injection");

		return EXIT_SUCCESS;
	} catch (const std::exception& e) {
		std::cerr << e.what() << '\n';

		return EXIT_FAILURE;
	}
}
