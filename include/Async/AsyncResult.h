#ifndef TinyDiAsyncResultH
#define TinyDiAsyncResultH

#include "Async/AsyncException.h"
#include "Threading/IMainThreadQueue.h"
#include "Threading/MainThreadQueue.h"
#include <atomic>
#include <exception>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <type_traits>
#include <utility>

// Runs work on a background thread and delivers the outcome through a
// IMainThreadQueue, so then()/onError() callbacks run on its owning thread.
// The default uses the implementation installed in MainThreadQueue.
// A result can be consumed once, by then() or await().
template <typename T>
class AsyncResult final
{
public:
	AsyncResult() = default;
	~AsyncResult() = default;
	AsyncResult(const AsyncResult&) = default;
	AsyncResult& operator=(const AsyncResult&) = default;
	AsyncResult(AsyncResult&&) = default;
	AsyncResult& operator=(AsyncResult&&) = default;

	explicit AsyncResult(std::future<T>&& future)
		: AsyncResult(MainThreadQueue::queue(), std::move(future))
	{
	}

	template <typename F, std::enable_if_t<std::is_invocable_r_v<T, std::decay_t<F>>, int> = 0>
	explicit AsyncResult(F&& func)
		: AsyncResult(MainThreadQueue::queue(), std::forward<F>(func))
	{
	}

	AsyncResult(std::shared_ptr<IMainThreadQueue> queue, std::future<T>&& future)
		: queue(requireQueue(std::move(queue))),
		  future(std::make_shared<std::future<T>>(std::move(future)))
	{
	}

	template <typename F>
	AsyncResult(std::shared_ptr<IMainThreadQueue> queue, F&& func)
		: queue(requireQueue(std::move(queue))),
		  future(std::make_shared<std::future<T>>(std::async(std::launch::async, std::forward<F>(func))))
	{
	}

	AsyncResult& then(std::function<void(T)> onSuccess)
	{
		if (queue) {
			queue->requireOwnerThread();
		}

		claimResult();

		callbacks->onSuccess = std::move(onSuccess);
		*running = true;

		std::thread([f = future, cb = callbacks, r = running, q = queue]() {
			auto outcome = std::make_shared<Outcome>();

			try {
				outcome->value.emplace(f->get());
			}
			catch (const std::exception& e) {
				outcome->failed = true;
				outcome->error = e.what();
			}
			catch (const std::string& e) {
				outcome->failed = true;
				outcome->error = e;
			}
			catch (...) {
				outcome->failed = true;
				outcome->error = "Unknown error";
			}

			q->post([outcome, cb, r]() {
				try {
					deliver(*outcome, *cb);
				}
				catch (...) {
					*r = false;

					throw;
				}

				*r = false;
			});
		}).detach();

		return *this;
	}

	AsyncResult& onError(std::function<void(const AsyncException&)> onError)
	{
		if (queue) {
			queue->requireOwnerThread();
		}

		callbacks->onError = std::move(onError);

		return *this;
	}

	T await()
	{
		claimResult();

		return future->get();
	}

	bool pending() const
	{
		return *running;
	}

private:
	struct Callbacks {
		std::function<void(T)> onSuccess;
		std::function<void(const AsyncException&)> onError;
	};

	struct Outcome {
		std::optional<T> value;
		std::string error;
		bool failed = false;
	};

	static std::shared_ptr<IMainThreadQueue> requireQueue(std::shared_ptr<IMainThreadQueue> queue)
	{
		if (!queue) {
			throw std::invalid_argument("AsyncResult requires a main-thread queue.");
		}

		return queue;
	}

	static void deliver(Outcome& outcome, const Callbacks& callbacks)
	{
		if (outcome.failed) {
			if (callbacks.onError) {
				callbacks.onError(AsyncException(outcome.error));
			}

			return;
		}

		if (callbacks.onSuccess) {
			callbacks.onSuccess(std::move(*outcome.value));
		}
	}

	void claimResult()
	{
		if (!future) {
			throw AsyncException("AsyncResult has no operation attached.");
		}

		if (consumed->exchange(true)) {
			throw AsyncException("AsyncResult was already consumed by then() or await().");
		}
	}

	std::shared_ptr<IMainThreadQueue> queue;
	std::shared_ptr<std::future<T>> future;
	std::shared_ptr<Callbacks> callbacks = std::make_shared<Callbacks>();
	std::shared_ptr<std::atomic<bool>> running = std::make_shared<std::atomic<bool>>(false);
	std::shared_ptr<std::atomic<bool>> consumed = std::make_shared<std::atomic<bool>>(false);
};

#endif
