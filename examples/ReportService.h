#ifndef TinyDiExampleReportServiceH
#define TinyDiExampleReportServiceH

#include "Async/AsyncResult.h"
#include "ILogger.h"
#include "Threading/MainThreadQueue.h"
#include <chrono>
#include <memory>
#include <stdexcept>
#include <thread>
#include <utility>

// Runs slow work on a background thread. The worker lambda only uses its own copies
// of the inputs; it never touches the DI container. The logger is not assumed to be
// thread-safe, so the worker reaches it through MainThreadQueue::synchronize.
class ReportService final
{
public:
	explicit ReportService(std::shared_ptr<ILogger> logger)
		: logger(std::move(logger))
	{
	}

	AsyncResult<int> countPagesAsync(const int documentSize) const
	{
		return AsyncResult<int>([logger = logger, documentSize]() {
			// Blocks this worker until the main thread has run the lambda.
			MainThreadQueue::synchronize([logger]() {
				logger->log(L"Counting pages...");
			});

			std::this_thread::sleep_for(std::chrono::milliseconds(50));

			if (documentSize < 0) {
				throw std::invalid_argument("The document size cannot be negative.");
			}

			return (documentSize + 499) / 500;
		});
	}

private:
	std::shared_ptr<ILogger> logger;
};

#endif
