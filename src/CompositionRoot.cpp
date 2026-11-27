#include "DI/CompositionRoot.h"
#include "DI/DIModuleRegistry.h"
#include <utility>
#include <stdexcept>

std::unique_ptr<CompositionRoot> CompositionRoot::instance;
DIContainer* CompositionRoot::appInjectorOverride = nullptr;

CompositionRoot::CompositionRoot()
	: injector_(std::make_unique<DIContainer>())
{
}

CompositionRoot* CompositionRoot::getInstance()
{
	if (instance) {
		return instance.get();
	}

	static bool initializing = false;

	if (initializing) {
		throw std::runtime_error("CompositionRoot: reentrant initialization; "
				"configure modules using the supplied container, not appInjector().");
	}

	initializing = true;

	try {
		// Publish only after startup succeeds; failure leaves no partial root.
		auto candidate = std::unique_ptr<CompositionRoot>(new CompositionRoot());
		candidate->configure();
		candidate->injector().verify();
		instance = std::move(candidate);
	} catch (...) {
		initializing = false;
		throw;
	}

	initializing = false;

	return instance.get();
}

void CompositionRoot::deleteInstance()
{
	instance.reset();
}

DIContainer& CompositionRoot::injector()
{
	return *injector_;
}

void CompositionRoot::configure()
{
	DIModuleRegistry::instance().configureAll(*injector_);
}

void CompositionRoot::setAppInjector(DIContainer* injectorOverride)
{
	appInjectorOverride = injectorOverride;
}

DIContainer& appInjector()
{
	if (CompositionRoot::appInjectorOverride) {
		return *CompositionRoot::appInjectorOverride;
	}

	return CompositionRoot::getInstance()->injector();
}
