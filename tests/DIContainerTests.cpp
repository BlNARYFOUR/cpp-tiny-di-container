#include "DI/DIContainer.h"
#include "DI/CompositionRoot.h"
#include "DI/DIModuleRegistry.h"
#include "ILogger.h"
#include "ConsoleLogger.h"
#include "IGreetingService.h"
#include "GreetingService.h"
#include <cstddef>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>

namespace {
	void require(bool condition, const std::string& message)
	{
		if (!condition) {
			throw std::runtime_error(message);
		}
	}

	template <class TAction>
	void requireRuntimeError(const TAction& action, const std::string& expectedText)
	{
		try {
			action();
		} catch (const std::runtime_error& e) {
			require(std::string(e.what()).find(expectedText) != std::string::npos,
					"Exception did not contain the expected diagnostic.");

			return;
		}

		throw std::runtime_error("Expected std::runtime_error.");
	}

	void testConstructorInjectionAndLifetimes()
	{
		DIContainer container;
		container.bind<ILogger>().to<ConsoleLogger>().asSingleton();

		const auto logger = container.resolve<ILogger>();
		require(logger == container.resolve<ILogger>(), "Singleton resolution must retain the same instance.");
		require(logger == container.resolve<const ILogger>(), "Read-only singleton resolution changed identity.");
		require(logger.get() == container.resolvePtr<ILogger>(), "Raw singleton access must retain its owner.");

		const auto first = container.resolveUnique<GreetingService>();
		const auto second = container.resolveUnique<GreetingService>();
		require(first.get() != second.get(), "Unique resolutions must produce independent services.");

		requireRuntimeError([&container]() { container.resolveUnique<IGreetingService>(); }, "no binding");
		container.bind<IGreetingService>().to<GreetingService>();

		const auto service = container.resolveUnique<IGreetingService>();
		service->greet(L"interface binding");

		requireRuntimeError([&container]() { container.resolveUnique<ILogger>(); }, "singleton");

		DIContainer transientContainer;
		transientContainer.bind<ILogger>().to<ConsoleLogger>();

		const auto firstLogger = transientContainer.resolve<ILogger>();
		const auto secondLogger = transientContainer.resolve<ILogger>();
		require(firstLogger != secondLogger, "Transient shared resolutions must produce independent instances.");
		requireRuntimeError([&transientContainer]() { transientContainer.resolvePtr<ILogger>(); }, "transient");
	}

	void testInstanceBindings()
	{
		ConsoleLogger borrowedLogger;
		DIContainer borrowedContainer;
		borrowedContainer.bindInstance<ILogger>(&borrowedLogger);
		require(&borrowedLogger == borrowedContainer.resolvePtr<ILogger>(), "Borrowed resolution changed identity.");

		const auto ownedLogger = std::make_shared<ConsoleLogger>();
		DIContainer sharedContainer;
		sharedContainer.bind<ILogger>().to(ownedLogger);
		require(ownedLogger == sharedContainer.resolve<ILogger>(), "Shared instance resolution changed identity.");

		const ConsoleLogger constLogger;
		const ILogger* const constInterface = &constLogger;
		DIContainer constContainer;
		constContainer.bind<ILogger>().to(constInterface);
		require(constInterface == constContainer.resolvePtr<const ILogger>(), "Const binding changed identity.");
		requireRuntimeError([&constContainer]() { constContainer.resolvePtr<ILogger>(); }, "const instance");
		requireRuntimeError([&constContainer]() {
			constContainer.bind<ILogger>().to<ConsoleLogger>();
		}, "duplicate binding");

		DIContainer constReferenceContainer;
		constReferenceContainer.bind<ILogger>().to(constLogger);
		require(constInterface == constReferenceContainer.resolvePtr<const ILogger>(),
				"Const reference binding changed identity.");

		DIContainer constInstanceContainer;
		constInstanceContainer.bindInstance(constInterface);
		require(constInterface == constInstanceContainer.resolvePtr<const ILogger>(),
				"Const instance binding changed identity.");
	}

	void testFactoriesAndMultibindings()
	{
		DIContainer uniqueContainer;
		uniqueContainer.bind<ILogger>().toFactory([](const DIContainer&) {
			return std::make_unique<ConsoleLogger>();
		});

		const auto first = uniqueContainer.resolveUnique<ILogger>();
		const auto second = uniqueContainer.resolve<ILogger>();
		require(first.get() != second.get(), "Unique-pointer factories must create fresh instances.");

		DIContainer sharedContainer;
		sharedContainer.bind<ILogger>().toFactory([](const DIContainer&) {
			return std::make_shared<ConsoleLogger>();
		}).asSingleton();
		require(sharedContainer.resolve<ILogger>() == sharedContainer.resolve<ILogger>(),
				"Singleton factories must cache their result.");

		DIContainer multiContainer;
		multiContainer.bindMulti<ILogger>().to<ConsoleLogger>().toFactory([](const DIContainer&) {
			return std::make_shared<ConsoleLogger>();
		});

		constexpr std::size_t EXPECTED_LOGGER_COUNT = 2;
		const auto loggers = multiContainer.resolveAll<ILogger>();
		require(EXPECTED_LOGGER_COUNT == loggers.size(), "Multibinding resolution omitted an implementation.");
		require(loggers.front() != loggers.back(), "Multibindings must retain independent implementations.");
	}

	void testFactoryBasePointerAdjustment()
	{
		// String streams have multiple stream bases. Preserve the ostream
		// subobject pointer before type erasure, not the derived-object address.
		std::wostream* expectedStream = nullptr;
		DIContainer container;
		container.bind<std::wostream>().toFactory([&expectedStream](const DIContainer&) {
			auto stream = std::make_unique<std::wstringstream>();
			expectedStream = stream.get();

			return stream;
		});

		const auto stream = container.resolveUnique<std::wostream>();
		require(expectedStream == stream.get(), "Unique factory lost the adjusted base pointer.");

		const auto sharedStream = container.resolve<std::wostream>();
		require(expectedStream == sharedStream.get(), "Shared factory lost the adjusted base pointer.");
	}

	void testFailureDiagnostics()
	{
		DIContainer missingContainer;
		missingContainer.bind<IGreetingService>().to<GreetingService>();
		requireRuntimeError([&missingContainer]() { missingContainer.verify(); }, "no binding");

		DIContainer duplicateContainer;
		duplicateContainer.bind<ILogger>().to<ConsoleLogger>();
		requireRuntimeError([&duplicateContainer]() {
			duplicateContainer.bind<ILogger>().to<ConsoleLogger>();
		}, "duplicate binding");

		DIContainer circularContainer;
		circularContainer.bind<ILogger>().toFactory([](const DIContainer& container) {
			return container.resolve<ILogger>();
		}).asSingleton();
		requireRuntimeError([&circularContainer]() { circularContainer.resolvePtr<ILogger>(); }, "circular");
		requireRuntimeError([&circularContainer]() { circularContainer.resolve<ILogger>(); }, "circular");
	}

	void testCompositionRootAndStartupRetry()
	{
		DIContainer overrideContainer;
		CompositionRoot::setAppInjector(&overrideContainer);
		require(&overrideContainer == &appInjector(), "Application injector override was ignored.");
		CompositionRoot::setAppInjector(nullptr);

		const auto attempts = std::make_shared<int>(0);
		DIModuleRegistry::instance().add([attempts](DIContainer&) {
			++*attempts;

			if (1 == *attempts) {
				throw std::runtime_error("Simulated configuration failure.");
			}

			requireRuntimeError([]() { CompositionRoot::getInstance(); }, "reentrant initialization");
		});

		requireRuntimeError([]() { CompositionRoot::getInstance(); }, "Simulated configuration failure");

		CompositionRoot* const root = CompositionRoot::getInstance();
		constexpr int EXPECTED_CONFIGURATION_ATTEMPTS = 2;
		require(EXPECTED_CONFIGURATION_ATTEMPTS == *attempts, "Failed startup left a partially initialized root.");
		require(root == CompositionRoot::getInstance(), "Composition root must be reused after successful startup.");
		require(root->injector().resolve<ILogger>() == root->injector().resolve<ILogger>(),
				"Logging module did not configure its singleton.");
		require(nullptr != root->injector().resolveUnique<IGreetingService>().get(),
				"Greeting module did not configure its service.");
		CompositionRoot::deleteInstance();
	}
}

int main()
{
	try {
		testConstructorInjectionAndLifetimes();
		testInstanceBindings();
		testFactoriesAndMultibindings();
		testFactoryBasePointerAdjustment();
		testFailureDiagnostics();
		testCompositionRootAndStartupRetry();
		std::wcout << L"All DI integration tests passed.\n";

		return EXIT_SUCCESS;
	} catch (const std::exception& e) {
		CompositionRoot::setAppInjector(nullptr);
		CompositionRoot::deleteInstance();
		std::cerr << e.what() << '\n';

		return EXIT_FAILURE;
	}
}
