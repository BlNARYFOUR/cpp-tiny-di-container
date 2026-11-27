#ifndef TinyDiMainThreadDispatcherH
#define TinyDiMainThreadDispatcherH

#include "Threading/IMainThreadQueue.h"
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <exception>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <queue>
#include <stdexcept>
#include <thread>
#include <utility>

// Thread-safe queue of callbacks that must run on one chosen thread (usually the
// main/UI thread). Any thread may call post(); only the constructing thread may call
// processPending(), typically from its event or message loop.
class MainThreadDispatcher final : public IMainThreadQueue
{
public:
	MainThreadDispatcher() = default;
	MainThreadDispatcher(const MainThreadDispatcher&) = delete;
	MainThreadDispatcher& operator=(const MainThreadDispatcher&) = delete;
	MainThreadDispatcher(MainThreadDispatcher&&) = delete;
	MainThreadDispatcher& operator=(MainThreadDispatcher&&) = delete;
	~MainThreadDispatcher() override = default;

	void post(std::function<void()> task) override
	{
		{
			const std::lock_guard<std::mutex> lock(mutex);
			tasks.push(std::move(task));
		}

		available.notify_one();
	}

	// Like TThread::Synchronize: runs the task on the owning thread and blocks the caller until
	// it has finished. On the owning thread the task runs immediately. An exception thrown by
	// the task is rethrown to the caller. The owning thread must keep calling processPending();
	// if it never does, or blocks while waiting for this caller, both threads wait forever.
	void synchronize(std::function<void()> task) override
	{
		if (ownerThread == std::this_thread::get_id()) {
			task();

			return;
		}

		const auto completion = std::make_shared<std::promise<void>>();
		std::future<void> finished = completion->get_future();

		post([task = std::move(task), completion]() {
			try {
				task();
				completion->set_value();
			}
			catch (...) {
				completion->set_exception(std::current_exception());
			}
		});

		finished.get();
	}

	// Runs the tasks queued when the call started and returns how many ran. Tasks
	// posted meanwhile wait for the next call. If a task throws, the exception
	// propagates and the remaining tasks stay queued.
	std::size_t processPending()
	{
		requireOwnerThread();

		std::size_t limit = 0;

		{
			const std::lock_guard<std::mutex> lock(mutex);
			limit = tasks.size();
		}

		std::size_t processed = 0;

		while (processed < limit) {
			std::function<void()> task;

			{
				const std::lock_guard<std::mutex> lock(mutex);

				if (tasks.empty()) {
					break;
				}

				task = std::move(tasks.front());
				tasks.pop();
			}

			++processed;
			task();
		}

		return processed;
	}

	bool hasPending() const
	{
		const std::lock_guard<std::mutex> lock(mutex);

		return !tasks.empty();
	}

	// Blocks until a task is queued or the timeout expires. Returns whether a task is
	// queued. Intended for loops without a native message pump, such as console programs.
	bool waitForPending(const std::chrono::milliseconds timeout)
	{
		std::unique_lock<std::mutex> lock(mutex);

		return available.wait_for(lock, timeout, [this]() { return !tasks.empty(); });
	}

	void requireOwnerThread() const override
	{
		if (ownerThread != std::this_thread::get_id()) {
			throw std::logic_error("Callbacks must be registered and processed on the dispatcher's owning thread.");
		}
	}

private:
	std::thread::id ownerThread = std::this_thread::get_id();
	mutable std::mutex mutex;
	std::condition_variable available;
	std::queue<std::function<void()>> tasks;
};

#endif
