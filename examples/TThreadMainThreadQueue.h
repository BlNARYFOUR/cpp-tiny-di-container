#ifndef TinyDiExampleTThreadMainThreadQueueH
#define TinyDiExampleTThreadMainThreadQueueH

#include "Threading/IMainThreadQueue.h"
#include <System.Classes.hpp>
#include <exception>
#include <functional>
#include <stdexcept>
#include <thread>
#include <utility>

// Optional C++Builder adapter. Construct on the application's main thread.
class TThreadMainThreadQueue final : public IMainThreadQueue
{
public:
	TThreadMainThreadQueue() = default;
	~TThreadMainThreadQueue() override = default;
	TThreadMainThreadQueue(const TThreadMainThreadQueue&) = delete;
	TThreadMainThreadQueue& operator=(const TThreadMainThreadQueue&) = delete;
	TThreadMainThreadQueue(TThreadMainThreadQueue&&) = delete;
	TThreadMainThreadQueue& operator=(TThreadMainThreadQueue&&) = delete;

	void post(std::function<void()> task) override
	{
		System::Classes::TThread::ForceQueue(nullptr,
				System::Classes::_di_TThreadProcedure([task = std::move(task)]() {
					task();
				}));
	}

	void synchronize(std::function<void()> task) override
	{
		if (ownerThread == std::this_thread::get_id()) {
			task();

			return;
		}

		std::exception_ptr failure;

		System::Classes::TThread::Synchronize(nullptr,
				System::Classes::_di_TThreadProcedure([task = std::move(task), &failure]() {
					try {
						task();
					} catch (...) {
						failure = std::current_exception();
					}
				}));

		if (failure) {
			std::rethrow_exception(failure);
		}
	}

	void requireOwnerThread() const override
	{
		if (ownerThread != std::this_thread::get_id()) {
			throw std::logic_error("Callbacks must be registered on the main thread.");
		}
	}

private:
	std::thread::id ownerThread = std::this_thread::get_id();
};

#endif
