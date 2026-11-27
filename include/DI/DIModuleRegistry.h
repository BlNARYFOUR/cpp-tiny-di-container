#ifndef DIModuleRegistryH
#define DIModuleRegistryH

#include <functional>
#include <vector>
#include <utility>

class DIContainer;

class DIModuleRegistry final
{
public:
	using Configurator = std::function<void(DIContainer&)>;

	DIModuleRegistry(const DIModuleRegistry&) = delete;
	DIModuleRegistry& operator=(const DIModuleRegistry&) = delete;
	DIModuleRegistry(DIModuleRegistry&&) = delete;
	DIModuleRegistry& operator=(DIModuleRegistry&&) = delete;
	~DIModuleRegistry() = default;

	static DIModuleRegistry& instance()
	{
		static DIModuleRegistry registry;

		return registry;
	}

	void add(Configurator configurator)
	{
		configurators.push_back(std::move(configurator));
	}

	void configureAll(DIContainer& container) const
	{
		for (const auto& configurator : configurators) {
			configurator(container);
		}
	}

private:
	DIModuleRegistry() = default;

	std::vector<Configurator> configurators;
};

// Module translation units must be linked directly into the executable.
// Unreferenced modules in static libraries may be discarded by the linker.
class DIModuleRegistrar final
{
public:
	explicit DIModuleRegistrar(DIModuleRegistry::Configurator configurator)
	{
		DIModuleRegistry::instance().add(std::move(configurator));
	}
};

#endif
