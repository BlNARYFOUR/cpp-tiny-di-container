#ifndef TinyDiMainThreadQueueH
#define TinyDiMainThreadQueueH

#include "Threading/IMainThreadQueue.h"
#include "Threading/MainThreadDispatcher.h"
#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <utility>

// Initialize once on the application's main thread before creating async results.
class MainThreadQueue final
{
public:
	MainThreadQueue() = delete;

	static void initialize()
	{
		std::shared_ptr<IMainThreadQueue> currentQueue;

		{
			const std::lock_guard<std::mutex> lock(mutex);

			if (!sharedQueue) {
				sharedDispatcher = std::make_shared<MainThreadDispatcher>();
				sharedQueue = sharedDispatcher;
			}

			currentQueue = sharedQueue;
		}

		currentQueue->requireOwnerThread();
	}

	static void initialize(std::shared_ptr<IMainThreadQueue> queue)
	{
		if (!queue) {
			throw std::invalid_argument("MainThreadQueue requires a queue implementation.");
		}

		queue->requireOwnerThread();

		const std::lock_guard<std::mutex> lock(mutex);

		if (sharedQueue && sharedQueue != queue) {
			throw std::logic_error("The initialized main-thread queue cannot be replaced.");
		}

		sharedQueue = std::move(queue);
	}

	static std::shared_ptr<IMainThreadQueue> queue()
	{
		const std::lock_guard<std::mutex> lock(mutex);

		if (!sharedQueue) {
			throw std::logic_error("Call MainThreadQueue::initialize() on the main thread first.");
		}

		return sharedQueue;
	}

	// Manual pumping is available only for the built-in queue selected by initialize().
	static std::shared_ptr<MainThreadDispatcher> dispatcher()
	{
		const std::lock_guard<std::mutex> lock(mutex);

		if (!sharedQueue) {
			throw std::logic_error("Call MainThreadQueue::initialize() on the main thread first.");
		}

		if (!sharedDispatcher) {
			throw std::logic_error("A custom main-thread queue must use its own event loop.");
		}

		return sharedDispatcher;
	}

	static void post(std::function<void()> task)
	{
		queue()->post(std::move(task));
	}

	// Equivalent of TThread::Synchronize(nullptr, task): see MainThreadDispatcher::synchronize.
	static void synchronize(std::function<void()> task)
	{
		queue()->synchronize(std::move(task));
	}

	static std::size_t processPending()
	{
		return dispatcher()->processPending();
	}

	static bool hasPending()
	{
		return dispatcher()->hasPending();
	}

	static bool waitForPending(const std::chrono::milliseconds timeout)
	{
		return dispatcher()->waitForPending(timeout);
	}

private:
	inline static std::mutex mutex;
	inline static std::shared_ptr<IMainThreadQueue> sharedQueue;
	inline static std::shared_ptr<MainThreadDispatcher> sharedDispatcher;
};

#endif
