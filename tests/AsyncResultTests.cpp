#include "Async/AsyncException.h"
#include "Async/AsyncResult.h"
#include "DI/DIContainer.h"
#include "Threading/IMainThreadQueue.h"
#include "Threading/MainThreadDispatcher.h"
#include "Threading/MainThreadQueue.h"
#include "TestMainThreadQueue.h"
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <exception>
#include <future>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>

namespace {
	void require(const bool condition, const std::string& message)
	{
		if (!condition) {
			throw std::runtime_error(message);
		}
	}

	template <typename F>
	void requireLogicError(const F& action, const std::string& message)
	{
		try {
			action();
		} catch (const std::logic_error&) {
			return;
		}

		require(false, message);
	}

	void testDefaultQueueRequiresInitialization()
	{
		std::atomic<bool> started = false;

		requireLogicError([&started]() {
			AsyncResult<int> result([&started]() {
				started = true;

				return 1;
			});
		}, "Default async work must reject missing queue initialization.");

		require(!started, "Work must not start when the default queue is unavailable.");

		std::promise<int> promise;

		promise.set_value(1);

		requireLogicError([&promise]() {
			AsyncResult<int> result(promise.get_future());
		}, "Wrapping a future must reject missing queue initialization.");

		requireLogicError([]() {
			MainThreadQueue::processPending();
		}, "Pumping must reject missing queue initialization.");

		requireLogicError([]() {
			MainThreadQueue::queue();
		}, "Accessing the queue interface must reject missing initialization.");
	}

	template <class TCondition>
	void pumpUntil(MainThreadDispatcher& dispatcher, const TCondition& done)
	{
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);

		while (!done()) {
			require(std::chrono::steady_clock::now() < deadline, "Timed out waiting for a callback.");
			dispatcher.waitForPending(std::chrono::milliseconds(20));
			dispatcher.processPending();
		}
	}

	void testSuccessRunsOnPumpingThread()
	{
		const auto dispatcher = std::make_shared<MainThreadDispatcher>();
		const std::thread::id mainThread = std::this_thread::get_id();
		std::thread::id workerThread;
		std::thread::id callbackThread;
		int received = 0;
		bool done = false;

		AsyncResult<int> result(dispatcher, [&workerThread]() {
			workerThread = std::this_thread::get_id();

			return 42;
		});

		result.then([&](const int value) {
			callbackThread = std::this_thread::get_id();
			received = value;
			done = true;
		});

		require(result.pending(), "A result with a registered continuation must be pending.");
		pumpUntil(*dispatcher, [&done]() { return done; });

		require(42 == received, "The continuation received the wrong value.");
		require(mainThread == callbackThread, "The continuation must run on the pumping thread.");
		require(mainThread != workerThread, "The work must run on a background thread.");
		require(!result.pending(), "A delivered result must no longer be pending.");
	}

	void testErrorsAreDelivered()
	{
		const auto dispatcher = std::make_shared<MainThreadDispatcher>();
		std::string standardMessage;
		std::string unknownMessage;
		std::string unicodeMessage;
		bool successCalled = false;
		int delivered = 0;

		AsyncResult<int> standard(dispatcher, []() -> int { throw std::runtime_error("boom"); });
		standard
			.then([&successCalled](const int) { successCalled = true; })
			.onError([&](const AsyncException& e) {
				standardMessage = e.what();
				++delivered;
			});

		AsyncResult<int> unknown(dispatcher, []() -> int { throw 7; });
		unknown
			.then([&successCalled](const int) { successCalled = true; })
			.onError([&](const AsyncException& e) {
				unknownMessage = e.what();
				++delivered;
			});

		const std::string utf8 = "caf\xC3\xA9";
		AsyncResult<int> unicode(dispatcher, [&utf8]() -> int { throw AsyncException(utf8); });
		unicode
			.then([&successCalled](const int) { successCalled = true; })
			.onError([&](const AsyncException& e) {
				unicodeMessage = e.what();
				++delivered;
			});

		pumpUntil(*dispatcher, [&delivered]() { return 3 == delivered; });

		require(!successCalled, "The success continuation must not run after a failure.");
		require("boom" == standardMessage, "The standard exception text was lost.");
		require("Unknown error" == unknownMessage, "Non-standard exceptions need a fallback message.");
		require(utf8 == unicodeMessage, "UTF-8 message bytes must be preserved.");
	}

	void testFailureWithoutErrorHandlerIsDropped()
	{
		const auto dispatcher = std::make_shared<MainThreadDispatcher>();
		AsyncResult<int> result(dispatcher, []() -> int { throw std::runtime_error("ignored"); });
		result.then([](const int) {});

		pumpUntil(*dispatcher, [&result]() { return !result.pending(); });
	}

	void testDiscardedHandleStillDelivers()
	{
		const auto dispatcher = std::make_shared<MainThreadDispatcher>();
		bool done = false;

		AsyncResult<int>(dispatcher, []() { return 1; }).then([&done](const int) { done = true; });
		pumpUntil(*dispatcher, [&done]() { return done; });
	}

	void testMoveOnlyResults()
	{
		const auto dispatcher = std::make_shared<MainThreadDispatcher>();
		int received = 0;

		AsyncResult<std::unique_ptr<int>> result(dispatcher, []() { return std::make_unique<int>(9); });
		result.then([&received](std::unique_ptr<int> value) { received = *value; });

		pumpUntil(*dispatcher, [&received]() { return 0 != received; });
		require(9 == received, "A move-only result was not delivered.");
	}

	void testAwaitAndSingleConsumption()
	{
		const auto dispatcher = std::make_shared<MainThreadDispatcher>();

		AsyncResult<int> result(dispatcher, []() { return 5; });
		require(5 == result.await(), "await() returned the wrong value.");

		bool threw = false;

		try {
			result.await();
		} catch (const AsyncException&) {
			threw = true;
		}

		require(threw, "A second consumption must be rejected.");

		AsyncResult<int> failing(dispatcher, []() -> int { throw std::runtime_error("await failure"); });
		threw = false;

		try {
			failing.await();
		} catch (const std::runtime_error& e) {
			threw = std::string("await failure") == e.what();
		}

		require(threw, "await() must rethrow the worker's exception.");

		AsyncResult<int> copy(dispatcher, []() { return 1; });
		const AsyncResult<int> alias = copy;
		copy.then([](const int) {});

		threw = false;

		try {
			AsyncResult<int> sameOperation = alias;
			sameOperation.then([](const int) {});
		} catch (const AsyncException&) {
			threw = true;
		}

		require(threw, "Copies share one operation and must be consumed once.");
		pumpUntil(*dispatcher, [&copy]() { return !copy.pending(); });
	}

	void testInvalidUse()
	{
		bool threw = false;

		try {
			AsyncResult<int> empty;
			empty.then([](const int) {});
		} catch (const AsyncException&) {
			threw = true;
		}

		require(threw, "A default-constructed result must reject then().");

		threw = false;

		try {
			AsyncResult<int> noDispatcher(nullptr, []() { return 1; });
		} catch (const std::invalid_argument&) {
			threw = true;
		}

		require(threw, "A missing dispatcher must be rejected.");
	}

	void testCallbackExceptionKeepsRemainingTasks()
	{
		MainThreadDispatcher dispatcher;
		bool secondRan = false;

		dispatcher.post([]() { throw std::runtime_error("callback failure"); });
		dispatcher.post([&secondRan]() { secondRan = true; });

		bool threw = false;

		try {
			dispatcher.processPending();
		} catch (const std::runtime_error&) {
			threw = true;
		}

		require(threw, "A callback exception must propagate from processPending().");
		require(!secondRan && dispatcher.hasPending(), "Remaining tasks must stay queued.");
		require(1 == dispatcher.processPending() && secondRan, "The remaining task must run on the next pump.");
	}

	void testPostedTasksWaitForNextPump()
	{
		MainThreadDispatcher dispatcher;
		int runs = 0;

		dispatcher.post([&]() {
			++runs;
			dispatcher.post([&runs]() { ++runs; });
		});

		require(1 == dispatcher.processPending(), "Tasks posted during a pump must wait.");
		require(1 == runs && dispatcher.hasPending(), "The nested task ran too early.");
		require(1 == dispatcher.processPending() && 2 == runs, "The nested task never ran.");
	}

	void testDefaultQueueDeliversSuccessAndError()
	{
		MainThreadQueue::initialize();

		const auto dispatcher = MainThreadQueue::dispatcher();

		MainThreadQueue::initialize();

		require(dispatcher == MainThreadQueue::dispatcher(), "Repeated initialization must keep the same queue.");

		requireLogicError([]() {
			MainThreadQueue::initialize(std::make_shared<TestMainThreadQueue>());
		}, "The initialized built-in queue must not be replaced.");

		const std::thread::id mainThread = std::this_thread::get_id();
		int successCount = 0;
		int errorCount = 0;

		AsyncResult<int> result([]() {
			return 42;
		});

		result.then([mainThread, &successCount](const int value) {
			require(mainThread == std::this_thread::get_id(), "Default success callback ran off the main thread.");
			require(42 == value, "Default success callback received the wrong value.");

			++successCount;
		});

		AsyncResult<std::string>([]() -> std::string {
			throw std::runtime_error("default failure");
		}).then([](const std::string&) {
			require(false, "Default failure must not call the success handler.");
		}).onError([mainThread, &errorCount](const AsyncException& error) {
			require(mainThread == std::this_thread::get_id(), "Default error callback ran off the main thread.");
			require(std::string("default failure") == error.what(), "Default failure text was lost.");

			++errorCount;
		});

		require(result.pending(), "Default continuation must be pending before pumping.");

		pumpUntil(*dispatcher, [&successCount, &errorCount]() {
			return 1 == successCount && 1 == errorCount;
		});

		require(!result.pending(), "Default continuation must stop being pending after delivery.");
	}

	void testDefaultFutureAndHandleCopies()
	{
		std::promise<std::unique_ptr<int>> promise;

		promise.set_value(std::make_unique<int>(9));

		AsyncResult<std::unique_ptr<int>> result(promise.get_future());
		AsyncResult<std::unique_ptr<int>> alias(result);
		AsyncResult<std::unique_ptr<int>> moved(std::move(alias));
		int received = 0;

		moved.then([&received](std::unique_ptr<int> value) {
			received = *value;
		});

		pumpUntil(*MainThreadQueue::dispatcher(), [&moved]() {
			return !moved.pending();
		});

		require(9 == received, "Default future constructor must deliver move-only values.");

		bool threw = false;

		try {
			result.await();
		} catch (const AsyncException&) {
			threw = true;
		}

		require(threw, "Default constructors must preserve shared single-consumption semantics.");

		AsyncResult<int> awaited([]() {
			return 5;
		});

		require(5 == awaited.await(), "Default await() must work without pumping the queue.");
	}

	void testQueueRejectsWrongThread()
	{
		bool taskRan = false;
		bool callbackRan = false;

		MainThreadQueue::post([&taskRan]() {
			taskRan = true;
		});

		AsyncResult<int> result([]() {
			return 1;
		});

		auto worker = std::async(std::launch::async, [&result]() {
			requireLogicError([]() {
				MainThreadQueue::initialize();
			}, "A worker must not take ownership of the default queue.");

			requireLogicError([]() {
				MainThreadQueue::processPending();
			}, "A worker must not execute main-thread callbacks.");

			requireLogicError([&result]() {
				result.then([](const int) {});
			}, "A worker must not register a success callback.");

			requireLogicError([&result]() {
				result.onError([](const AsyncException&) {});
			}, "A worker must not register an error callback.");
		});

		worker.get();

		require(!taskRan, "Rejected pumping must leave tasks queued.");

		result.then([&callbackRan](const int) {
			callbackRan = true;
		});

		pumpUntil(*MainThreadQueue::dispatcher(), [&callbackRan]() {
			return callbackRan;
		});

		require(taskRan, "Rejected use must not discard queued tasks.");

		bool postedFromWorker = false;

		auto poster = std::async(std::launch::async, [&postedFromWorker]() {
			MainThreadQueue::post([&postedFromWorker]() {
				postedFromWorker = true;
			});
		});

		poster.get();

		require(!postedFromWorker, "Posting from a worker must not execute the task inline.");
		require(MainThreadQueue::waitForPending(std::chrono::milliseconds(0)), "Worker-posted task was lost.");
		require(1 == MainThreadQueue::processPending(), "Main-thread pump must execute the worker-posted task.");
		require(postedFromWorker && !MainThreadQueue::hasPending(), "The worker-posted task must be delivered once.");
	}

	void testSynchronizeRunsInlineOnMainThread()
	{
		const std::thread::id mainThread = std::this_thread::get_id();
		std::thread::id taskThread;
		bool ran = false;

		MainThreadQueue::synchronize([&]() {
			taskThread = std::this_thread::get_id();
			ran = true;
		});

		require(ran && mainThread == taskThread, "synchronize() on the main thread must run the task inline.");
		require(!MainThreadQueue::hasPending(), "Inline synchronize() must not queue a task.");
	}

	void testSynchronizeBlocksWorkerUntilMainThreadRuns()
	{
		const std::thread::id mainThread = std::this_thread::get_id();
		std::thread::id taskThread;
		bool taskRan = false;
		std::atomic<bool> workerReturned = false;
		bool seenByWorker = false;

		auto worker = std::async(std::launch::async, [&]() {
			MainThreadQueue::synchronize([&]() {
				taskThread = std::this_thread::get_id();
				taskRan = true;
			});

			seenByWorker = taskRan;
			workerReturned = true;
		});

		std::this_thread::sleep_for(std::chrono::milliseconds(100));
		require(!workerReturned, "The worker must wait while the main thread does not pump.");

		pumpUntil(*MainThreadQueue::dispatcher(), [&taskRan]() { return taskRan; });
		worker.get();

		require(mainThread == taskThread, "The synchronized task must run on the main thread.");
		require(seenByWorker && workerReturned, "The task must have finished before the worker resumed.");
	}

	void testSynchronizeRethrowsToWorker()
	{
		auto worker = std::async(std::launch::async, []() {
			try {
				MainThreadQueue::synchronize([]() {
					throw std::runtime_error("sync failure");
				});
			}
			catch (const std::runtime_error& e) {
				return std::string(e.what());
			}

			return std::string();
		});

		pumpUntil(*MainThreadQueue::dispatcher(), [&worker]() {
			return std::future_status::ready == worker.wait_for(std::chrono::milliseconds(0));
		});

		require("sync failure" == worker.get(), "The task's exception must be rethrown in the worker.");
		require(!MainThreadQueue::hasPending(), "A failing synchronized task must not stay queued.");
	}

	void testSynchronizeInsideAsyncResult()
	{
		const std::thread::id mainThread = std::this_thread::get_id();
		std::thread::id taskThread;
		int received = 0;

		AsyncResult<int> result([&taskThread]() {
			int value = 0;

			MainThreadQueue::synchronize([&value, &taskThread]() {
				taskThread = std::this_thread::get_id();
				value = 7;
			});

			return value;
		});

		result.then([&received](const int value) {
			received = value;
		});

		pumpUntil(*MainThreadQueue::dispatcher(), [&result]() { return !result.pending(); });

		require(7 == received, "The value produced through synchronize() was lost.");
		require(mainThread == taskThread, "synchronize() inside AsyncResult must run on the main thread.");
	}

	void testExplicitCustomQueue()
	{
		const auto implementation = std::make_shared<TestMainThreadQueue>();
		const std::shared_ptr<IMainThreadQueue> queue = implementation;
		const std::thread::id mainThread = std::this_thread::get_id();
		int received = 0;
		std::promise<int> promise;

		promise.set_value(3);

		AsyncResult<int> futureResult(queue, promise.get_future());
		futureResult.then([mainThread, &received](const int value) {
			require(mainThread == std::this_thread::get_id(), "Custom future callback ran on the wrong thread.");
			received += value;
		});

		AsyncResult<int> workerResult(queue, []() {
			return 4;
		});

		workerResult.then([mainThread, &received](const int value) {
			require(mainThread == std::this_thread::get_id(), "Custom worker callback ran on the wrong thread.");
			received += value;
		});

		pumpUntil(implementation->dispatcher(), [&futureResult, &workerResult]() {
			return !futureResult.pending() && !workerResult.pending();
		});

		require(7 == received, "Explicit interface constructors must deliver both result types.");
		require(2 == implementation->postedCount(), "Explicit results must post through the supplied interface.");
	}

	void testCustomQueueConfiguration(const std::shared_ptr<TestMainThreadQueue>& implementation)
	{
		bool nullRejected = false;

		try {
			MainThreadQueue::initialize(nullptr);
		} catch (const std::invalid_argument&) {
			nullRejected = true;
		}

		require(nullRejected, "Installing a null queue must be rejected.");

		auto worker = std::async(std::launch::async, [implementation]() {
			requireLogicError([implementation]() {
				MainThreadQueue::initialize(implementation);
			}, "A custom queue must be installed on its owner thread.");
		});

		worker.get();

		requireLogicError([]() {
			MainThreadQueue::queue();
		}, "Rejected initialization must not install the custom queue.");

		DIContainer container;

		container.bind<IMainThreadQueue>().to(implementation);
		MainThreadQueue::initialize(container.resolve<IMainThreadQueue>());
		MainThreadQueue::initialize(implementation);
		MainThreadQueue::initialize();

		require(implementation == MainThreadQueue::queue(), "DI installation must preserve the resolved instance.");

		requireLogicError([]() {
			MainThreadQueue::initialize(std::make_shared<TestMainThreadQueue>());
		}, "An initialized custom queue must not be replaced.");

		requireLogicError([]() {
			MainThreadQueue::dispatcher();
		}, "A custom queue must not expose a second built-in dispatcher.");

		requireLogicError([]() {
			MainThreadQueue::processPending();
		}, "Custom callbacks must be processed by their own event loop.");

		requireLogicError([]() {
			MainThreadQueue::hasPending();
		}, "Custom queues must not report the built-in queue's pending state.");

		requireLogicError([]() {
			MainThreadQueue::waitForPending(std::chrono::milliseconds(0));
		}, "Custom queues must not wait on a different queue.");
	}

	void testInstalledCustomQueue(const std::shared_ptr<TestMainThreadQueue>& implementation)
	{
		const std::thread::id mainThread = std::this_thread::get_id();
		bool posted = false;
		bool errorDelivered = false;
		int received = 0;
		int wrappedValue = 0;

		MainThreadQueue::post([mainThread, &posted]() {
			require(mainThread == std::this_thread::get_id(), "Facade post ran on the wrong thread.");
			posted = true;
		});

		require(!posted, "A custom post must not run inline.");

		AsyncResult<int> success([mainThread]() {
			int value = 0;

			MainThreadQueue::synchronize([mainThread, &value]() {
				require(mainThread == std::this_thread::get_id(), "Custom synchronize ran on the wrong thread.");
				value = 42;
			});

			return value;
		});

		auto worker = std::async(std::launch::async, [&success]() {
			requireLogicError([&success]() {
				success.then([](const int) {});
			}, "Custom queues must enforce success registration thread affinity.");

			requireLogicError([&success]() {
				success.onError([](const AsyncException&) {});
			}, "Custom queues must enforce error registration thread affinity.");
		});

		worker.get();

		success.then([mainThread, &received](const int value) {
			require(mainThread == std::this_thread::get_id(), "Custom success callback ran on the wrong thread.");
			received = value;
		});

		AsyncResult<int> failure([]() -> int {
			MainThreadQueue::synchronize([]() {
				throw std::runtime_error("custom sync failure");
			});

			return 0;
		});

		failure.then([](const int) {
			require(false, "A failed custom synchronization must not call the success handler.");
		}).onError([mainThread, &errorDelivered](const AsyncException& error) {
			require(mainThread == std::this_thread::get_id(), "Custom error callback ran on the wrong thread.");
			require(std::string("custom sync failure") == error.what(), "Custom synchronization lost its exception.");
			errorDelivered = true;
		});

		std::promise<int> promise;

		promise.set_value(9);

		AsyncResult<int> wrapped(promise.get_future());

		wrapped.then([&wrappedValue](const int value) {
			wrappedValue = value;
		});

		pumpUntil(implementation->dispatcher(), [&success, &failure, &wrapped]() {
			return !success.pending() && !failure.pending() && !wrapped.pending();
		});

		require(posted && errorDelivered, "The installed interface must deliver facade posts and async errors.");
		require(42 == received && 9 == wrappedValue,
				"Default worker and future constructors must use the installed interface.");
		require(4 == implementation->postedCount(), "Every facade post and async outcome must use the custom queue.");
		require(2 == implementation->synchronizedCount(), "Worker synchronizations must use the custom queue.");
	}
}

int main(const int argc, char** argv)
{
	try {
		testDefaultQueueRequiresInitialization();
		testExplicitCustomQueue();

		if (2 == argc && std::string("--custom-queue") == argv[1]) {
			const auto implementation = std::make_shared<TestMainThreadQueue>();

			testCustomQueueConfiguration(implementation);
			testInstalledCustomQueue(implementation);

			return EXIT_SUCCESS;
		}

		require(1 == argc, "Unknown async test arguments.");

		testSuccessRunsOnPumpingThread();
		testErrorsAreDelivered();
		testFailureWithoutErrorHandlerIsDropped();
		testDiscardedHandleStillDelivers();
		testMoveOnlyResults();
		testAwaitAndSingleConsumption();
		testInvalidUse();
		testCallbackExceptionKeepsRemainingTasks();
		testPostedTasksWaitForNextPump();
		testDefaultQueueDeliversSuccessAndError();
		testDefaultFutureAndHandleCopies();
		testQueueRejectsWrongThread();
		testSynchronizeRunsInlineOnMainThread();
		testSynchronizeBlocksWorkerUntilMainThreadRuns();
		testSynchronizeRethrowsToWorker();
		testSynchronizeInsideAsyncResult();

		return EXIT_SUCCESS;
	} catch (const std::exception& e) {
		std::cerr << "Async test failed: " << e.what() << '\n';

		return EXIT_FAILURE;
	}
}
