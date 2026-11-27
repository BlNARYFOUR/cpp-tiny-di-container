#ifndef TinyDiIMainThreadQueueH
#define TinyDiIMainThreadQueueH

#include <functional>

class IMainThreadQueue
{
public:
	virtual ~IMainThreadQueue() = default;
	IMainThreadQueue(const IMainThreadQueue&) = delete;
	IMainThreadQueue& operator=(const IMainThreadQueue&) = delete;
	IMainThreadQueue(IMainThreadQueue&&) = delete;
	IMainThreadQueue& operator=(IMainThreadQueue&&) = delete;

	// Thread-safe: enqueue without invoking inline, then execute once on the owner
	// thread. Report enqueue failures by throwing; keep accepting work until drained.
	virtual void post(std::function<void()> task) = 0;

	// Thread-safe: execute on the owner thread and wait, or execute inline when
	// already there. Rethrow task exceptions in the caller.
	virtual void synchronize(std::function<void()> task) = 0;

	// Throw std::logic_error unless called on the thread that executes callbacks.
	virtual void requireOwnerThread() const = 0;

protected:
	IMainThreadQueue() = default;
};

#endif
