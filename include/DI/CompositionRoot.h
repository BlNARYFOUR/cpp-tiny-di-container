#ifndef CompositionRootH
#define CompositionRootH

#include <memory>
#include "DI/DIContainer.h"

class CompositionRoot
{
public:
	CompositionRoot(const CompositionRoot&) = delete;
	CompositionRoot& operator=(const CompositionRoot&) = delete;
	CompositionRoot(CompositionRoot&&) = delete;
	CompositionRoot& operator=(CompositionRoot&&) = delete;
	virtual ~CompositionRoot() = default;

	static CompositionRoot* getInstance();
	static void deleteInstance();

	DIContainer& injector();
	virtual void configure();

	// Borrowed override: reset it before destroying the supplied container.
	static void setAppInjector(DIContainer* injectorOverride);
	static DIContainer* appInjectorOverride;

protected:
	CompositionRoot();

private:
	static std::unique_ptr<CompositionRoot> instance;
	std::unique_ptr<DIContainer> injector_;
};

DIContainer& appInjector();

#endif
