#ifndef TinyDiTestMainThreadQueueH
#define TinyDiTestMainThreadQueueH

#include "Threading/IMainThreadQueue.h"
#include "Threading/MainThreadDispatcher.h"
#include <atomic>
#include <functional>
#include <utility>

class TestMainThreadQueue final : public IMainThreadQueue
{
public:
	TestMainThreadQueue() = default;
	~TestMainThreadQueue() override = default;
	TestMainThreadQueue(const TestMainThreadQueue&) = delete;
	TestMainThreadQueue& operator=(const TestMainThreadQueue&) = delete;
	TestMainThreadQueue(TestMainThreadQueue&&) = delete;
	TestMainThreadQueue& operator=(TestMainThreadQueue&&) = delete;

	void post(std::function<void()> task) override
	{
		++posts;
		backend.post(std::move(task));
	}

	void synchronize(std::function<void()> task) override
	{
		++synchronizations;
		backend.synchronize(std::move(task));
	}

	void requireOwnerThread() const override
	{
		backend.requireOwnerThread();
	}

	MainThreadDispatcher& dispatcher()
	{
		return backend;
	}

	int postedCount() const
	{
		return posts.load();
	}

	int synchronizedCount() const
	{
		return synchronizations.load();
	}

private:
	MainThreadDispatcher backend;
	std::atomic<int> posts = 0;
	std::atomic<int> synchronizations = 0;
};

#endif
