#include "DI/CompositionRoot.h"
#include "ILogger.h"
#include "Threading/MainThreadQueue.h"
#include "ReportService.h"
#include <chrono>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <string>

int main()
{
	try {
		MainThreadQueue::initialize();

		// Resolve everything on the main thread before any background work starts.
		const auto logger = appInjector().resolve<ILogger>();
		const auto reportService = appInjector().resolveUnique<ReportService>();

		int outstanding = 0;

		const auto onDone = [&outstanding]() { --outstanding; };

		auto pages = reportService->countPagesAsync(1200);
		++outstanding;
		pages
			.then([logger, &onDone](const int count) {
				logger->log(L"Pages: " + std::to_wstring(count));
				onDone();
			})
			.onError([logger, &onDone](const AsyncException&) {
				logger->log(L"Counting failed.");
				onDone();
			});

		auto invalid = reportService->countPagesAsync(-1);
		++outstanding;
		invalid
			.then([&onDone](const int) { onDone(); })
			.onError([&onDone](const AsyncException& e) {
				std::cerr << "Expected error: " << e.what() << '\n';
				onDone();
			});

		// A GUI application calls processPending() from its message loop instead.
		while (0 < outstanding) {
			MainThreadQueue::waitForPending(std::chrono::milliseconds(100));
			MainThreadQueue::processPending();
		}

		return EXIT_SUCCESS;
	} catch (const std::exception& e) {
		std::cerr << e.what() << '\n';

		return EXIT_FAILURE;
	}
}
