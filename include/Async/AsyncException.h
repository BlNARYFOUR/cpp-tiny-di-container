#ifndef TinyDiAsyncExceptionH
#define TinyDiAsyncExceptionH

#include <stdexcept>
#include <string>

// The message is UTF-8 encoded text, available through what().
class AsyncException final : public std::runtime_error
{
public:
	explicit AsyncException(const std::string& message)
		: std::runtime_error(message)
	{
	}

	AsyncException(const AsyncException&) = default;
	AsyncException(AsyncException&&) = default;
	AsyncException& operator=(const AsyncException&) = delete;
	AsyncException& operator=(AsyncException&&) = delete;
	~AsyncException() override = default;
};

#endif
