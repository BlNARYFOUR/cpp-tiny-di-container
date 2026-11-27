#ifndef DIContainerH
#define DIContainerH

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <vector>
#include <stdexcept>
#include <sstream>
#include <typeindex>
#include <type_traits>
#include <utility>
#include <cstddef>

// Constructor parameters are inferred using the "any_type" technique
// also used by Boost.DI. Dependency resolution happens at runtime.
#ifndef DI_MAX_CTOR_PARAMS
#define DI_MAX_CTOR_PARAMS 10
#endif

class DIContainer;

namespace di_detail {
	template <class TParent>
	struct any_type {
		const DIContainer* container;

		template <class T,
				class = typename std::enable_if<!std::is_same<typename std::decay<T>::type, TParent>::value>::type>
		operator T() const;
	};

	// Excluding the parent prevents copy/move constructors from matching.
	template <class TParent>
	struct any_probe_for {
		template <class T,
				class = typename std::enable_if<!std::is_same<typename std::decay<T>::type, TParent>::value>::type>
		operator T() const;
	};

	template <class T, class, class = void>
	struct can_construct : std::false_type {};

	template <class T, std::size_t... Is>
	struct can_construct<T, std::index_sequence<Is...>,
			std::void_t<decltype(T((static_cast<void>(Is), std::declval<any_probe_for<T>>())...))>>
		: std::true_type {};

	template <class T, std::size_t N>
	constexpr bool can_construct_with_n = can_construct<T, std::make_index_sequence<N>>::value;

	template <class T>
	constexpr std::size_t detect_arity_impl()
	{
		if constexpr (can_construct_with_n<T, 0>) {
			return 0;
		} else if constexpr (can_construct_with_n<T, 1>) {
			return 1;
		} else if constexpr (can_construct_with_n<T, 2>) {
			return 2;
		} else if constexpr (can_construct_with_n<T, 3>) {
			return 3;
		} else if constexpr (can_construct_with_n<T, 4>) {
			return 4;
		} else if constexpr (can_construct_with_n<T, 5>) {
			return 5;
		} else if constexpr (can_construct_with_n<T, 6>) {
			return 6;
		} else if constexpr (can_construct_with_n<T, 7>) {
			return 7;
		} else if constexpr (can_construct_with_n<T, 8>) {
			return 8;
		} else if constexpr (can_construct_with_n<T, 9>) {
			return 9;
		} else if constexpr (can_construct_with_n<T, 10>) {
			return 10;
		} else {
			return 0;
		}
	}

	// Only the next arity is checked for ambiguity; overloads with gaps
	// between their arities are not detected.
	template <class T>
	constexpr std::size_t detect_arity()
	{
		constexpr std::size_t arity = detect_arity_impl<T>();
		static_assert(arity >= DI_MAX_CTOR_PARAMS || !can_construct_with_n<T, arity + 1>,
				"DIContainer: ambiguous constructor - type is constructible with more "
				"than one arity (e.g. defaulted parameters or overloads). Constructor "
				"injection requires a single injectable constructor.");

		return arity;
	}

	template <class T>
	constexpr bool is_auto_constructible_impl()
	{
		if constexpr (can_construct_with_n<T, 0>) {
			return true;
		} else if constexpr (can_construct_with_n<T, 1>) {
			return true;
		} else if constexpr (can_construct_with_n<T, 2>) {
			return true;
		} else if constexpr (can_construct_with_n<T, 3>) {
			return true;
		} else if constexpr (can_construct_with_n<T, 4>) {
			return true;
		} else if constexpr (can_construct_with_n<T, 5>) {
			return true;
		} else if constexpr (can_construct_with_n<T, 6>) {
			return true;
		} else if constexpr (can_construct_with_n<T, 7>) {
			return true;
		} else if constexpr (can_construct_with_n<T, 8>) {
			return true;
		} else if constexpr (can_construct_with_n<T, 9>) {
			return true;
		} else if constexpr (can_construct_with_n<T, 10>) {
			return true;
		} else {
			return false;
		}
	}

	template <class T>
	constexpr bool is_auto_constructible = is_auto_constructible_impl<T>();

	using unique_void_ptr = std::unique_ptr<void, std::function<void(void*)>>;

	template <class TFactory, class = void>
	struct returns_unique_ptr : std::false_type {};

	template <class TFactory>
	struct returns_unique_ptr<TFactory,
			typename std::enable_if<
				std::is_same<
					typename std::decay<decltype(std::declval<TFactory>()(std::declval<const DIContainer&>()))>::type,
					std::unique_ptr<typename std::decay<
						decltype(std::declval<TFactory>()(std::declval<const DIContainer&>()))
					>::type::element_type>
				>::value
			>::type
		> : std::true_type {};

	template <class TFactory>
	struct returns_raw_ptr
		: std::is_pointer<typename std::decay<
			decltype(std::declval<TFactory>()(std::declval<const DIContainer&>()))
		>::type> {};

	struct binding_entry {
		std::function<std::shared_ptr<void>(const DIContainer&)> factory;
		std::function<unique_void_ptr(const DIContainer&)> unique_factory;
	};

	struct multi_binding_entry {
		std::function<std::shared_ptr<void>(const DIContainer&)> factory;
	};
}

class DIContainer {
public:
	template <class TInterface>
	struct binding_builder {
		DIContainer& container;

		struct singleton_builder {
			DIContainer& container;

			void asSingleton()
			{
				container.singleton_types_.insert(std::type_index(typeid(TInterface)));
			}
		};

		template <class TImpl>
		singleton_builder to()
		{
			static_assert(std::is_same<TInterface, TImpl>::value ||
					std::is_base_of<TInterface, TImpl>::value,
					"Implementation must be same as or derive from Interface");
			container.checkNotBound<TInterface>(std::type_index(typeid(TInterface)));
			container.bindings_[std::type_index(typeid(TInterface))] = {
				[](const DIContainer& c) -> std::shared_ptr<TInterface> {
					return std::make_shared<TImpl>(c.create<TImpl>());
				},
				[](const DIContainer& c) -> di_detail::unique_void_ptr {
					std::unique_ptr<TInterface> ptr = std::make_unique<TImpl>(c.create<TImpl>());

					return di_detail::unique_void_ptr(ptr.release(),
							[](void* p) { delete static_cast<TInterface*>(p); });
				},
			};

			return singleton_builder{container};
		}

		// Borrowed instances remain owned by the caller.
		void to(TInterface* ptr)
		{
			container.bindInstance<TInterface>(ptr);
		}

		void to(const TInterface* ptr)
		{
			container.bindInstance<const TInterface>(ptr);
		}

		void to(const TInterface& ref)
		{
			container.bindInstance<const TInterface>(&ref);
		}

		void to(std::shared_ptr<TInterface> ptr)
		{
			container.checkNotBound<TInterface>(std::type_index(typeid(TInterface)));
			container.shared_instances_[std::type_index(typeid(TInterface))] = std::move(ptr);
		}

		// Raw-pointer factories transfer ownership; shared-pointer factories
		// cannot supply resolveUnique().
		template <class TFactory,
				class = typename std::enable_if<!di_detail::returns_unique_ptr<TFactory>::value>::type>
		singleton_builder toFactory(TFactory factory)
		{
			container.checkNotBound<TInterface>(std::type_index(typeid(TInterface)));
			std::function<di_detail::unique_void_ptr(const DIContainer&)> uniqueFactory;

			if constexpr (di_detail::returns_raw_ptr<TFactory>::value) {
				uniqueFactory = [factory](const DIContainer& c) -> di_detail::unique_void_ptr {
					TInterface* const ptr = factory(c);

					return di_detail::unique_void_ptr(ptr,
							[](void* p) { delete static_cast<TInterface*>(p); });
				};
			}

			container.bindings_[std::type_index(typeid(TInterface))] = {
				[factory](const DIContainer& c) -> std::shared_ptr<void> {
					return std::shared_ptr<TInterface>(factory(c));
				},
				uniqueFactory,
			};

			return singleton_builder{container};
		}

		// Unique-pointer factories support both resolution modes, but cannot
		// be chained with asSingleton().
		template <class TFactory,
				class = typename std::enable_if<di_detail::returns_unique_ptr<TFactory>::value>::type,
				class = void>
		void toFactory(TFactory factory)
		{
			container.checkNotBound<TInterface>(std::type_index(typeid(TInterface)));
			const auto sharedFactory = std::make_shared<TFactory>(std::move(factory));
			container.bindings_[std::type_index(typeid(TInterface))] = {
				[sharedFactory](const DIContainer& c) -> std::shared_ptr<void> {
					return std::shared_ptr<TInterface>((*sharedFactory)(c));
				},
				[sharedFactory](const DIContainer& c) -> di_detail::unique_void_ptr {
					std::unique_ptr<TInterface> ptr = (*sharedFactory)(c);

					return di_detail::unique_void_ptr(ptr.release(),
							[](void* p) { delete static_cast<TInterface*>(p); });
				},
			};
		}

		template <class TFactoryClass, std::shared_ptr<TInterface>(TFactoryClass::*Method)()>
		singleton_builder toFactory()
		{
			container.checkNotBound<TInterface>(std::type_index(typeid(TInterface)));
			container.bindings_[std::type_index(typeid(TInterface))] = {
				[](const DIContainer& c) -> std::shared_ptr<void> {
					const auto factory = c.resolve<TFactoryClass>();

					return std::shared_ptr<TInterface>((factory.get()->*Method)());
				},
				{},
			};

			return singleton_builder{container};
		}

		template <class TFactoryClass, TInterface*(TFactoryClass::*Method)()>
		singleton_builder toFactory()
		{
			container.checkNotBound<TInterface>(std::type_index(typeid(TInterface)));
			container.bindings_[std::type_index(typeid(TInterface))] = {
				[](const DIContainer& c) -> std::shared_ptr<void> {
					const auto factory = c.resolve<TFactoryClass>();

					return std::shared_ptr<TInterface>((factory.get()->*Method)());
				},
				[](const DIContainer& c) -> di_detail::unique_void_ptr {
					const auto factory = c.resolve<TFactoryClass>();

					return di_detail::unique_void_ptr((factory.get()->*Method)(),
							[](void* p) { delete static_cast<TInterface*>(p); });
				},
			};

			return singleton_builder{container};
		}

		template <class TFactoryClass, std::unique_ptr<TInterface>(TFactoryClass::*Method)()>
		void toFactory()
		{
			container.checkNotBound<TInterface>(std::type_index(typeid(TInterface)));
			container.bindings_[std::type_index(typeid(TInterface))] = {
				[](const DIContainer& c) -> std::shared_ptr<void> {
					const auto factory = c.resolve<TFactoryClass>();

					return std::shared_ptr<TInterface>((factory.get()->*Method)());
				},
				[](const DIContainer& c) -> di_detail::unique_void_ptr {
					const auto factory = c.resolve<TFactoryClass>();
					auto ptr = (factory.get()->*Method)();

					return di_detail::unique_void_ptr(ptr.release(),
							[](void* p) { delete static_cast<TInterface*>(p); });
				},
			};
		}

		void asSingleton()
		{
			container.checkNotBound<TInterface>(std::type_index(typeid(TInterface)));
			container.bindings_[std::type_index(typeid(TInterface))] = {
				[](const DIContainer& c) -> std::shared_ptr<void> {
					return std::make_shared<TInterface>(c.create<TInterface>());
				},
				[](const DIContainer& c) -> di_detail::unique_void_ptr {
					return di_detail::unique_void_ptr(new TInterface(c.create<TInterface>()),
							[](void* p) { delete static_cast<TInterface*>(p); });
				},
			};
			container.singleton_types_.insert(std::type_index(typeid(TInterface)));
		}
	};

	template <class TInterface>
	binding_builder<TInterface> bind()
	{
		return binding_builder<TInterface>{*this};
	}

	template <class TInterface>
	struct multi_binding_builder {
		DIContainer& container;

		template <class TImpl>
		multi_binding_builder& to()
		{
			static_assert(std::is_same<TInterface, TImpl>::value ||
					std::is_base_of<TInterface, TImpl>::value,
					"Implementation must be same as or derive from Interface");
			const di_detail::multi_binding_entry entry{
				[](const DIContainer& c) -> std::shared_ptr<TInterface> {
					return std::make_shared<TImpl>(c.create<TImpl>());
				},
			};
			container.multi_bindings_[std::type_index(typeid(TInterface))].push_back(entry);

			return *this;
		}

		template <class TFactory>
		multi_binding_builder& toFactory(TFactory factory)
		{
			const di_detail::multi_binding_entry entry{
				[factory](const DIContainer& c) -> std::shared_ptr<void> {
					return std::shared_ptr<TInterface>(factory(c));
				},
			};
			container.multi_bindings_[std::type_index(typeid(TInterface))].push_back(entry);

			return *this;
		}
	};

	template <class TInterface>
	multi_binding_builder<TInterface> bindMulti()
	{
		return multi_binding_builder<TInterface>{*this};
	}

	template <class T>
	void bindInstance(T* ptr)
	{
		checkNotBound<T>(std::type_index(typeid(T)));

		if constexpr (std::is_const<T>::value) {
			const_instances_[std::type_index(typeid(T))] = static_cast<const void*>(ptr);
		} else {
			instances_[std::type_index(typeid(T))] = static_cast<void*>(ptr);
		}
	}

	// Raw access requires an external owner or a cached singleton.
	template <class T>
	T* resolvePtr() const
	{
		const auto key = std::type_index(typeid(T));
		const auto instance = instances_.find(key);

		if (instance != instances_.end()) {
			return static_cast<T*>(instance->second);
		}

		const auto constInstance = const_instances_.find(key);

		if (constInstance != const_instances_.end()) {
			if constexpr (std::is_const<T>::value) {
				return static_cast<T*>(constInstance->second);
			} else {
				throw std::runtime_error("DIContainer: cannot resolve a mutable pointer to a const instance.");
			}
		}

		const auto sharedInstance = shared_instances_.find(key);

		if (sharedInstance != shared_instances_.end()) {
			return static_cast<T*>(sharedInstance->second.get());
		}

		const auto singleton = singletons_.find(key);

		if (singleton != singletons_.end()) {
			return static_cast<T*>(singleton->second.get());
		}

		if (bindings_.find(key) != bindings_.end()) {
			if (singleton_types_.find(key) == singleton_types_.end()) {
				throw std::runtime_error("DIContainer: resolvePtr requires a singleton or a bound instance; "
						"use resolve or resolveUnique for transient bindings.");
			}

			return resolve<T>().get();
		}

		std::ostringstream message;
		message << "DIContainer: no binding found for type '" << typeid(T).name() << "'.\n"
				<< "  Did you forget to call bind<" << typeid(T).name() << ">().to(...)?";
		throw std::runtime_error(message.str());
	}

	template <class T>
	T create() const
	{
		const auto key = std::type_index(typeid(T));

		if (resolving_.count(key)) {
			std::ostringstream message;
			message << "DIContainer: circular dependency detected while creating '" << typeid(T).name() << "'.";
			throw std::runtime_error(message.str());
		}

		resolving_.insert(key);

		try {
			constexpr std::size_t arity = di_detail::detect_arity<T>();
			T result = create_with_arity<T>(std::integral_constant<std::size_t, arity>{});
			resolving_.erase(key);

			return result;
		} catch (...) {
			resolving_.erase(key);
			throw;
		}
	}

	template <class TInterface>
	std::shared_ptr<TInterface> resolve() const
	{
		const auto key = std::type_index(typeid(TInterface));
		const auto sharedInstance = shared_instances_.find(key);

		if (sharedInstance != shared_instances_.end()) {
			return std::static_pointer_cast<TInterface>(sharedInstance->second);
		}

		const auto singleton = singletons_.find(key);

		if (singleton != singletons_.end()) {
			return std::static_pointer_cast<TInterface>(singleton->second);
		}

		if (resolving_r_.count(key)) {
			std::ostringstream message;
			message << "DIContainer: circular dependency detected while resolving '"
					<< typeid(TInterface).name() << "'.";
			throw std::runtime_error(message.str());
		}

		resolving_r_.insert(key);

		try {
			const auto binding = bindings_.find(key);

			if (binding == bindings_.end()) {
				if constexpr (std::is_abstract<TInterface>::value ||
						!di_detail::is_auto_constructible<TInterface> ||
						!std::is_move_constructible<TInterface>::value) {
					std::ostringstream message;
					message << "DIContainer: no binding found for type '" << typeid(TInterface).name() << "'.\n"
							<< "  Did you forget to call bind<" << typeid(TInterface).name()
							<< ">().to<Impl>() in the composition root?";
					throw std::runtime_error(message.str());
				} else {
					auto result = std::make_shared<TInterface>(create<TInterface>());
					resolving_r_.erase(key);

					return result;
				}
			}

			const auto result = binding->second.factory(*this);

			if (singleton_types_.find(key) != singleton_types_.end()) {
				singletons_[key] = result;
			}

			resolving_r_.erase(key);

			return std::static_pointer_cast<TInterface>(result);
		} catch (...) {
			resolving_r_.erase(key);
			throw;
		}
	}

	template <class T>
	std::unique_ptr<T> createUnique() const
	{
		return std::make_unique<T>(create<T>());
	}

	template <class TInterface>
	std::unique_ptr<TInterface> resolveUnique() const
	{
		const auto key = std::type_index(typeid(TInterface));

		if (singleton_types_.find(key) != singleton_types_.end()) {
			std::ostringstream message;
			message << "DIContainer: cannot resolveUnique for singleton type '" << typeid(TInterface).name()
					<< "'.\n  Use resolve<" << typeid(TInterface).name() << ">() instead for singleton bindings.";
			throw std::runtime_error(message.str());
		}

		const auto binding = bindings_.find(key);

		if (binding == bindings_.end()) {
			if constexpr (std::is_abstract<TInterface>::value ||
					!di_detail::is_auto_constructible<TInterface> ||
					!std::is_move_constructible<TInterface>::value) {
				std::ostringstream message;
				message << "DIContainer: no binding found for type '" << typeid(TInterface).name() << "'.\n"
						<< "  Did you forget to call bind<" << typeid(TInterface).name()
						<< ">().to<Impl>() or register a custom factory?";
				throw std::runtime_error(message.str());
			} else {
				return std::make_unique<TInterface>(create<TInterface>());
			}
		}

		if (!binding->second.unique_factory) {
			std::ostringstream message;
			message << "DIContainer: resolveUnique not supported for type '" << typeid(TInterface).name()
					<< "' (registered via toFactory, use resolve instead).";
			throw std::runtime_error(message.str());
		}

		auto ptr = binding->second.unique_factory(*this);

		return std::unique_ptr<TInterface>(static_cast<TInterface*>(ptr.release()));
	}

	template <class TInterface>
	std::vector<std::shared_ptr<TInterface>> resolveAll() const
	{
		const auto binding = multi_bindings_.find(std::type_index(typeid(TInterface)));

		if (binding == multi_bindings_.end()) {
			return {};
		}

		std::vector<std::shared_ptr<TInterface>> result;
		result.reserve(binding->second.size());

		for (const auto& entry : binding->second) {
			result.push_back(std::static_pointer_cast<TInterface>(entry.factory(*this)));
		}

		return result;
	}

	template <class T>
	bool hasBinding() const
	{
		return bindings_.find(std::type_index(typeid(T))) != bindings_.end();
	}

	// Verification executes factories, including transient factories.
	// It does not verify multibindings or retain each top-level result.
	void verify() const
	{
		for (const auto& entry : bindings_) {
			entry.second.factory(*this);
		}
	}

private:
	template <class T> using A = di_detail::any_type<T>;

	template <class T>
	void checkNotBound(std::type_index key) const
	{
		if (bindings_.count(key) || instances_.count(key) || const_instances_.count(key) ||
				shared_instances_.count(key)) {
			std::ostringstream message;
			message << "DIContainer: duplicate binding for type '" << typeid(T).name() << "'.\n"
					<< "  Rebinding is not allowed. To use different bindings\n"
					<< "  (e.g. in tests), configure a separate DIContainer.";
			throw std::runtime_error(message.str());
		}
	}

	std::map<std::type_index, di_detail::binding_entry> bindings_;
	std::map<std::type_index, std::vector<di_detail::multi_binding_entry>> multi_bindings_;
	std::map<std::type_index, void*> instances_;
	std::map<std::type_index, const void*> const_instances_;
	std::map<std::type_index, std::shared_ptr<void>> shared_instances_;
	mutable std::map<std::type_index, std::shared_ptr<void>> singletons_;
	std::set<std::type_index> singleton_types_;
	mutable std::set<std::type_index> resolving_;
	mutable std::set<std::type_index> resolving_r_;

	template <class T>
	T create_with_arity(std::integral_constant<std::size_t, 0>) const
	{
		return T();
	}

	template <class T>
	T create_with_arity(std::integral_constant<std::size_t, 1>) const
	{
		return T(A<T>{this});
	}

	template <class T>
	T create_with_arity(std::integral_constant<std::size_t, 2>) const
	{
		return T(A<T>{this}, A<T>{this});
	}

	template <class T>
	T create_with_arity(std::integral_constant<std::size_t, 3>) const
	{
		return T(A<T>{this}, A<T>{this}, A<T>{this});
	}

	template <class T>
	T create_with_arity(std::integral_constant<std::size_t, 4>) const
	{
		return T(A<T>{this}, A<T>{this}, A<T>{this}, A<T>{this});
	}

	template <class T>
	T create_with_arity(std::integral_constant<std::size_t, 5>) const
	{
		return T(A<T>{this}, A<T>{this}, A<T>{this}, A<T>{this}, A<T>{this});
	}

	template <class T>
	T create_with_arity(std::integral_constant<std::size_t, 6>) const
	{
		return T(A<T>{this}, A<T>{this}, A<T>{this}, A<T>{this}, A<T>{this}, A<T>{this});
	}

	template <class T>
	T create_with_arity(std::integral_constant<std::size_t, 7>) const
	{
		return T(A<T>{this}, A<T>{this}, A<T>{this}, A<T>{this}, A<T>{this}, A<T>{this}, A<T>{this});
	}

	template <class T>
	T create_with_arity(std::integral_constant<std::size_t, 8>) const
	{
		return T(A<T>{this}, A<T>{this}, A<T>{this}, A<T>{this}, A<T>{this}, A<T>{this}, A<T>{this}, A<T>{this});
	}

	template <class T>
	T create_with_arity(std::integral_constant<std::size_t, 9>) const
	{
		return T(A<T>{this}, A<T>{this}, A<T>{this}, A<T>{this}, A<T>{this}, A<T>{this},
				A<T>{this}, A<T>{this}, A<T>{this});
	}

	template <class T>
	T create_with_arity(std::integral_constant<std::size_t, 10>) const
	{
		return T(A<T>{this}, A<T>{this}, A<T>{this}, A<T>{this}, A<T>{this}, A<T>{this},
				A<T>{this}, A<T>{this}, A<T>{this}, A<T>{this});
	}
};

namespace di_detail {
	template <class T>
	struct is_shared_ptr : std::false_type {};

	template <class T>
	struct is_shared_ptr<std::shared_ptr<T>> : std::true_type {};

	template <class T>
	struct shared_ptr_element { using type = T; };

	template <class T>
	struct shared_ptr_element<std::shared_ptr<T>> { using type = T; };

	template <class T>
	struct is_unique_ptr : std::false_type {};

	template <class T>
	struct is_unique_ptr<std::unique_ptr<T>> : std::true_type {};

	template <class T>
	struct unique_ptr_element { using type = T; };

	template <class T>
	struct unique_ptr_element<std::unique_ptr<T>> { using type = T; };

	template <class T>
	struct is_raw_ptr : std::false_type {};

	template <class T>
	struct is_raw_ptr<T*> : std::true_type {};

	template <class T>
	struct raw_ptr_element { using type = T; };

	template <class T>
	struct raw_ptr_element<T*> { using type = T; };

	template <class T>
	struct is_vector_of_shared_ptr : std::false_type {};

	template <class T>
	struct is_vector_of_shared_ptr<std::vector<std::shared_ptr<T>>> : std::true_type {};

	template <class T>
	struct vector_shared_ptr_element { using type = T; };

	template <class T>
	struct vector_shared_ptr_element<std::vector<std::shared_ptr<T>>> { using type = T; };

	template <class TParent>
	template <class T, class>
	any_type<TParent>::operator T() const
	{
		try {
			if constexpr (is_vector_of_shared_ptr<T>::value) {
				using element_t = typename vector_shared_ptr_element<T>::type;

				return container->resolveAll<element_t>();
			} else if constexpr (is_shared_ptr<T>::value) {
				using element_t = typename shared_ptr_element<T>::type;

				return container->resolve<element_t>();
			} else if constexpr (is_unique_ptr<T>::value) {
				using element_t = typename unique_ptr_element<T>::type;

				return container->resolveUnique<element_t>();
			} else if constexpr (is_raw_ptr<T>::value) {
				using element_t = typename raw_ptr_element<T>::type;

				return container->resolvePtr<element_t>();
			} else {
				return container->create<T>();
			}
		} catch (const std::runtime_error& e) {
			std::ostringstream message;
			message << e.what() << "\n  while constructing '" << typeid(TParent).name() << "'";
			throw std::runtime_error(message.str());
		}
	}
}

#endif
