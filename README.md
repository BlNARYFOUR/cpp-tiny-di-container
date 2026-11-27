# cpp-tiny-di-container

A lightweight C++17 dependency injection container with automatic constructor
injection, service lifetimes, factories, and modular registration.

Constructor parameters are inferred at compile time; registrations, object
creation, caching, and dependency resolution happen at runtime. The container,
optional composition root, and example use standard C++ only, without VCL or
Embarcadero RTL dependencies.

## Contents

1. [Basics](#basics)
2. [Composition root usage](#composition-root-usage)
3. [Module usage](#module-usage)
4. [Lifetimes and existing instances](#lifetimes-and-existing-instances)
5. [Constructor injection](#constructor-injection)
6. [Custom factories](#custom-factories)
7. [Multiple implementations](#multiple-implementations)
8. [Resolution rules](#resolution-rules)
9. [Checking registrations with hasBinding](#checking-registrations-with-hasbinding)
10. [Verification and errors](#verification-and-errors)
11. [Background work with AsyncResult](#background-work-with-asyncresult)
12. [Build and integration](#build-and-integration)
13. [API reference](#api-reference)
14. [Limits and lifetime precautions](#limits-and-lifetime-precautions)

## Basics

### What dependency injection does here

A service receives its dependencies through its constructor instead of looking
them up globally. The container chooses registered implementations and constructs
the object graph.

The example has two interfaces:

- [ILogger](examples/ILogger.h), implemented by
  [ConsoleLogger](examples/ConsoleLogger.h).
- [IGreetingService](examples/IGreetingService.h), implemented by
  [GreetingService](examples/GreetingService.h).

`GreetingService` takes `std::shared_ptr<ILogger>` in its constructor. Registering
the two interface mappings is enough for the container to inject the logger:

```cpp
#include "DI/DIContainer.h"
#include "ILogger.h"
#include "ConsoleLogger.h"
#include "IGreetingService.h"
#include "GreetingService.h"
#include <cstdlib>

int main()
{
    DIContainer container;
    container.bind<ILogger>().to<ConsoleLogger>().asSingleton();
    container.bind<IGreetingService>().to<GreetingService>();

    const auto service = container.resolveUnique<IGreetingService>();
    service->greet(L"dependency injection");

    return EXIT_SUCCESS;
}
```

Output:

```text
[info] Hello, dependency injection!
```

Both mappings are required in this interface-based example. The container cannot
infer which implementation to use for an abstract interface.

### Concrete types do not need self-bindings

If a concrete class has a supported injectable constructor, it can be constructed
without registering the class itself:

```cpp
DIContainer container;
container.bind<ILogger>().to<ConsoleLogger>().asSingleton();

const auto service = container.resolveUnique<GreetingService>();
service->greet(L"automatic construction");
```

Here only the logger interface needs registration. Writing
`bind<GreetingService>().to<GreetingService>()` is optional, not a prerequisite.
An explicit concrete binding is useful when registering a factory, selecting a
singleton lifetime, or including that class in `verify()`.

### Choosing a result type

| API | Result |
| --- | --- |
| `create<T>()` | A concrete `T` value. |
| `createUnique<T>()` | An exclusively owned concrete `std::unique_ptr<T>`. |
| `resolve<T>()` | A `std::shared_ptr<T>` from a binding, shared instance, singleton, or automatic construction. |
| `resolveUnique<T>()` | A fresh `std::unique_ptr<T>` from a compatible non-singleton binding or automatic construction. |
| `resolvePtr<T>()` | A borrowed `T*` whose owner must already exist or be retained as a singleton. |
| `resolveAll<T>()` | All multibindings as `std::vector<std::shared_ptr<T>>`. |

Prefer unique ownership for independent transient services. Use shared ownership
when sharing an object's lifetime is intentional, such as the singleton logger.
Raw pointers are for borrowed access, not ownership transfer from resolution.

**Example conventions:** the first example is a complete program. Later snippets
are independent alternatives, not a sequence to paste into one container.
Statement fragments belong inside a function and assume the relevant library and
example headers above, plus standard headers such as `<memory>`, `<utility>`,
`<vector>`, `<string>`, `<iostream>`, and `<stdexcept>`. Additional classes below
are illustrative definitions; put them in their own headers in an application.

## Composition root usage

The [composition root](include/DI/CompositionRoot.h) owns an application-wide
container. It provides a convenient entry point for configuring the graph once
through registered modules.

### Resolving at the application boundary

The supplied [main program](examples/main.cpp) resolves an interface:

```cpp
#include "DI/CompositionRoot.h"
#include "IGreetingService.h"
#include <cstdlib>
#include <exception>
#include <iostream>

int main()
{
    try {
        const auto service = appInjector().resolveUnique<IGreetingService>();
        service->greet(L"dependency injection");

        return EXIT_SUCCESS;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';

        return EXIT_FAILURE;
    }
}
```

Compile this with the logging and greeting module source files. On first use,
`appInjector()`:

1. Obtains `CompositionRoot::getInstance()`.
2. Creates a candidate root and container.
3. Runs the registered module configurators.
4. Calls the container's `verify()`.
5. Publishes the root only after initialization succeeds.

Later calls reuse the root and its container. Initialization failures propagate
as standard exceptions and destroy the candidate, allowing a later retry.
Reentrant initialization, such as calling `appInjector()` from a configurator,
is rejected with an explicit error.

Use this global access at the composition boundary. Services should receive their
dependencies through constructors, as `GreetingService` does.

### Direct access and teardown

`getInstance()` returns a borrowed root pointer; `injector()` returns a borrowed
reference to its container:

```cpp
CompositionRoot* const root = CompositionRoot::getInstance();
DIContainer& container = root->injector();

const auto service = container.resolveUnique<IGreetingService>();
service->greet(L"composition root");
```

The root is destroyed automatically at process exit.
`CompositionRoot::deleteInstance()` permits earlier teardown. Do not delete the
borrowed root pointer yourself or retain root/container references after teardown.
Calling `getInstance()` again creates a new root using the still-registered modules.

`configure()` runs the module configurators; it is not a reset operation.
Calling it again on an already configured root normally triggers duplicate-binding
errors. It is virtual, but the supplied `getInstance()` always constructs
`CompositionRoot` itself: deriving a class does not replace the global root.

### Overriding the application container for a test

Prefer a separate container for isolated tests. When code must use `appInjector()`,
an override redirects it without configuring or verifying the supplied container:

```cpp
DIContainer testContainer;
testContainer.bind<ILogger>().to<ConsoleLogger>().asSingleton();
testContainer.bind<IGreetingService>().to<GreetingService>();

CompositionRoot::setAppInjector(&testContainer);

try {
    const auto service = appInjector().resolveUnique<IGreetingService>();
    service->greet(L"test container");
} catch (...) {
    CompositionRoot::setAppInjector(nullptr);
    throw;
}

CompositionRoot::setAppInjector(nullptr);
```

The override is borrowed, not owned. Restore it before destroying its container,
including on exception paths. Resetting it returns access to the normal root;
setting an override does not destroy an existing root. The public
`appInjectorOverride` field holds this pointer, but prefer the setter.

## Module usage

Modules split registrations into focused source files.
[DIModuleRegistry](include/DI/DIModuleRegistry.h) stores configurator callbacks;
`DIModuleRegistrar` adds a callback during static initialization.

### A self-registering module

The [logging module](examples/LoggingModule.cpp) registers a singleton:

```cpp
#include "DI/DIContainer.h"
#include "DI/DIModuleRegistry.h"
#include "ILogger.h"
#include "ConsoleLogger.h"

namespace {
    void configureLogging(DIContainer& container)
    {
        container.bind<ILogger>().to<ConsoleLogger>().asSingleton();
    }

    const DIModuleRegistrar loggingModule(configureLogging);
}
```

In a separate source file, the [greeting module](examples/GreetingModule.cpp)
registers the other interface:

```cpp
#include "DI/DIContainer.h"
#include "DI/DIModuleRegistry.h"
#include "IGreetingService.h"
#include "GreetingService.h"

namespace {
    void configureGreetings(DIContainer& container)
    {
        container.bind<IGreetingService>().to<GreetingService>();
    }

    const DIModuleRegistrar greetingModule(configureGreetings);
}
```

Both modules are necessary for the interface-based application example.
The registrar stores the callback; it does not resolve services during static
initialization.

### Explicit registration and a locally owned container

You can register callbacks without a static registrar and configure your own
container without using `appInjector()`:

```cpp
DIModuleRegistry& registry = DIModuleRegistry::instance();
registry.add([](DIContainer& container) {
    container.bind<ILogger>().to<ConsoleLogger>().asSingleton();
});
registry.add([](DIContainer& container) {
    container.bind<IGreetingService>().to<GreetingService>();
});

DIContainer container;
registry.configureAll(container);
container.verify();

const auto service = container.resolveUnique<IGreetingService>();
service->greet(L"local composition");
```

Use this alternative without also linking modules that register the same types.
`add()` appends a callback. `configureAll()` invokes each stored callback against
the supplied container, stopping and propagating an exception if a callback fails.
It does not call `verify()` itself.

The registry is application-wide and cannot be copied or moved. There is no
remove/clear API. You can configure multiple fresh containers from it, but running
the callbacks twice against the same container usually attempts duplicate bindings.
Captured objects must remain valid for every later invocation: prefer value/owner
captures over references to short-lived locals.

### Linking and registration order

- Compile self-registering module source files directly into the executable, as
  [CMakeLists.txt](CMakeLists.txt) does. Unreferenced translation units in a static
  library may be discarded by the linker, preventing their registration.
- Cross-file static initialization order is not guaranteed. Do not rely on one
  module running before another.
- Configurators should register bindings using their supplied container, not
  resolve services or call `appInjector()`.
- Keep single-binding types disjoint across modules. Rebinding is rejected, not
  overwritten. Multiple modules can intentionally append multibindings.

## Lifetimes and existing instances

### Transient services

Type bindings are transient by default:

```cpp
DIContainer container;
container.bind<ILogger>().to<ConsoleLogger>();

const auto first = container.resolve<ILogger>();
const auto second = container.resolve<ILogger>();
std::wcout << std::boolalpha << (first == second) << L'\n';
```

This prints `false`: shared ownership of a result does not make its binding a
singleton. `resolveUnique<ILogger>()` also creates a fresh exclusively owned
instance for this binding.

### Singletons and the concrete shorthand

Chain `.asSingleton()` after a type binding:

```cpp
DIContainer container;
container.bind<ILogger>().to<ConsoleLogger>().asSingleton();

const auto first = container.resolve<ILogger>();
const auto second = container.resolve<ILogger>();
std::wcout << std::boolalpha << (first == second) << L'\n';
```

This prints `true`. The container caches the first normal resolution and retains
shared ownership of it. `resolvePtr<ILogger>()` can borrow this singleton, creating
and caching it first if necessary. `resolveUnique<ILogger>()` rejects it because
exclusive ownership would conflict with the singleton contract.

For a concrete singleton, use the self-binding shorthand:

```cpp
DIContainer container;
container.bind<ConsoleLogger>().asSingleton();

const auto first = container.resolve<ConsoleLogger>();
const auto second = container.resolve<ConsoleLogger>();
std::wcout << std::boolalpha << (first == second) << L'\n';
```

This is equivalent to
`bind<ConsoleLogger>().to<ConsoleLogger>().asSingleton()`.
Singletons are scoped to the registration key in a container: binding `ILogger`
does not also make a direct `ConsoleLogger` resolution use the same object.
The special behavior of `verify()` is explained [below](#verification-and-errors).

### Borrowed mutable instances

Register an existing object without transferring ownership:

```cpp
ConsoleLogger logger;
DIContainer container;
container.bind<ILogger>().to(&logger);

ILogger* const borrowed = container.resolvePtr<ILogger>();
borrowed->log(L"borrowed instance");
```

Alternatively, replace the registration above with
`container.bindInstance<ILogger>(&logger)`. Do not perform both registrations.
The explicit template argument matters: `bindInstance(&logger)` deduces
`ConsoleLogger`, not its `ILogger` interface.

The container never deletes a borrowed instance. Its owner must outlive every
consumer. Raw instance registration is for `resolvePtr()` and pointer injection;
it does not provide a shared/unique ownership binding.

### Const pointers and references

Const instance bindings preserve read-only access:

```cpp
const ConsoleLogger logger;
const ILogger* const interfacePointer = &logger;
DIContainer container;
container.bind<ILogger>().to(interfacePointer);

const ILogger* const borrowed = container.resolvePtr<const ILogger>();
borrowed->log(L"const instance");
```

Equivalent alternatives are `bindInstance<const ILogger>(interfacePointer)` and
`bind<ILogger>().to(logger)`, the reference overload. A reference registration
stores the object's address, not a copy, and is read-only even when the original
lvalue was mutable. Never bind a temporary through this overload.

`resolvePtr<ILogger>()` against a const binding throws instead of discarding
constness. Register the unqualified interface type through these overloads;
do not use `bind<const ILogger>()` as a general const-registration API.
Read-only shared access to a mutable shared/singleton registration is also
available through `resolve<const ILogger>()`.

### Shared existing instances

To share ownership of an object that already exists:

```cpp
const auto logger = std::make_shared<ConsoleLogger>();
DIContainer container;
container.bind<ILogger>().to(logger);

const auto resolved = container.resolve<ILogger>();
std::wcout << std::boolalpha << (logger == resolved) << L'\n';
```

This prints `true`. The container retains a shared owner; it does not create or
clone the object. Raw access through `resolvePtr<ILogger>()` is also available.
This registration is not a source for `resolveUnique()` or `create()`.

## Constructor injection

Each inferred constructor parameter is dispatched independently:

| Parameter form | Resolution used |
| --- | --- |
| Concrete value `T` | `create<T>()` |
| `std::shared_ptr<T>` | `resolve<T>()` |
| `std::unique_ptr<T>` | `resolveUnique<T>()` |
| `T*` or `const T*` | `resolvePtr<T>()` or `resolvePtr<const T>()` |
| `std::vector<std::shared_ptr<T>>` | `resolveAll<T>()` |

The [greeting service](examples/GreetingService.h) demonstrates shared-pointer
injection. These additional examples demonstrate the other forms.

### Exclusive dependency ownership

```cpp
class UniqueLoggingService final
{
public:
    explicit UniqueLoggingService(std::unique_ptr<ILogger> logger)
        : logger(std::move(logger))
    {
    }

    void run() const
    {
        logger->log(L"exclusively owned dependency");
    }

private:
    std::unique_ptr<ILogger> logger;
};
```

```cpp
DIContainer container;
container.bind<ILogger>().to<ConsoleLogger>();

const auto service = container.resolveUnique<UniqueLoggingService>();
service->run();
```

The logger binding must support unique resolution and must not be a singleton.
Polymorphic interfaces deleted through `std::unique_ptr` require a public virtual
destructor, as the example interfaces provide.

### Borrowed dependency access

```cpp
class BorrowedLoggingService final
{
public:
    explicit BorrowedLoggingService(const ILogger* logger)
        : logger(logger)
    {
    }

    void run() const
    {
        logger->log(L"borrowed dependency");
    }

private:
    const ILogger* logger;
};
```

```cpp
const ConsoleLogger logger;
DIContainer container;
container.bindInstance<const ILogger>(&logger);

const auto service = container.resolveUnique<BorrowedLoggingService>();
service->run();
```

This example supplies a valid non-null instance and keeps it alive longer than
the service. A transient factory cannot satisfy a raw-pointer dependency:
`resolvePtr()` rejects it rather than returning a dangling pointer.

### Concrete value dependencies

```cpp
class ValueLoggingService final
{
public:
    explicit ValueLoggingService(ConsoleLogger logger)
        : logger(std::move(logger))
    {
    }

    void run() const
    {
        logger.log(L"value dependency");
    }

private:
    ConsoleLogger logger;
};
```

```cpp
DIContainer container;
const auto service = container.create<ValueLoggingService>();
service.run();
```

The concrete logger value is constructed directly, without using an `ILogger`
binding. Value construction does not substitute instance/factory bindings for
the value's own type. For configuration values such as strings or integers, use
a custom factory to supply the intended values explicitly rather than relying
on automatic default construction.

Collection injection is demonstrated in
[Multiple implementations](#multiple-implementations). General borrowed-reference
injection is not a separate supported mechanism: prefer pointer parameters for
borrowed objects. Do not retain references to temporary argument values produced
during automatic construction.

## Custom factories

Factories let you choose construction explicitly, supply configuration, or create
types that cannot use automatic construction.

### Callable factories

The callable takes `const DIContainer&`. It can resolve other dependencies and
return a default-deleter unique pointer, a shared pointer, or an owning raw pointer.

Unique-pointer example:

```cpp
DIContainer container;
container.bind<ILogger>().to<ConsoleLogger>().asSingleton();
container.bind<IGreetingService>().toFactory([](const DIContainer& c) -> std::unique_ptr<IGreetingService> {
    return std::make_unique<GreetingService>(c.resolve<ILogger>());
});

const auto service = container.resolveUnique<IGreetingService>();
service->greet(L"unique factory");
```

Shared-pointer alternative:

```cpp
DIContainer container;
container.bind<ILogger>().to<ConsoleLogger>().asSingleton();
container.bind<IGreetingService>().toFactory([](const DIContainer& c) -> std::shared_ptr<IGreetingService> {
    return std::make_shared<GreetingService>(c.resolve<ILogger>());
}).asSingleton();

const auto service = container.resolve<IGreetingService>();
service->greet(L"shared factory");
```

Owning raw-pointer alternative:

```cpp
DIContainer container;
container.bind<ILogger>().to<ConsoleLogger>().asSingleton();
container.bind<IGreetingService>().toFactory([](const DIContainer& c) -> IGreetingService* {
    return new GreetingService(c.resolve<ILogger>());
});

const auto service = container.resolveUnique<IGreetingService>();
service->greet(L"raw-pointer factory");
```

The last factory transfers deletion responsibility; it must not return a borrowed
object or a framework-owned object. Prefer the smart-pointer alternatives.

| Factory result | `resolve<T>()` | `resolveUnique<T>()` | `.asSingleton()` |
| --- | --- | --- | --- |
| `std::unique_ptr<T>` | Converts the returned owner to shared ownership. | Transfers exclusive ownership. | Not supported by this overload. |
| `std::shared_ptr<T>` | Uses the returned shared owner. | Rejected. | Supported. |
| `T*` | Adopts the returned pointer into shared ownership. | Adopts it into unique ownership. | Supported; then unique resolution is rejected. |

Compatible derived pointer results are accepted for callable factories. Unique
results use the standard default deleter; custom-deleter unique pointers are not
supported by the unique-factory overload.

Shared/raw callable factories must be copyable and callable through the stored
const lambda capture. Unique-result factories may be move-only; the container
shares ownership of the callable internally between its two resolution adapters,
not ownership of every object the callable creates.

Factories are responsible for valid results and lifetime contracts. A factory can
deliberately return an existing shared owner, so an unmarked factory is not a
guarantee that its author returns a new object on each call.

### Non-movable services

Automatic owned construction creates a value before placing it in its final
allocation. A factory can allocate a non-copyable, non-movable service directly:

```cpp
class NonMovableService final
{
public:
    explicit NonMovableService(std::shared_ptr<ILogger> logger)
        : logger(std::move(logger))
    {
    }

    NonMovableService(const NonMovableService&) = delete;
    NonMovableService& operator=(const NonMovableService&) = delete;
    NonMovableService(NonMovableService&&) = delete;
    NonMovableService& operator=(NonMovableService&&) = delete;
    ~NonMovableService() = default;

    void run() const
    {
        logger->log(L"direct factory allocation");
    }

private:
    std::shared_ptr<ILogger> logger;
};
```

```cpp
DIContainer container;
container.bind<ILogger>().to<ConsoleLogger>().asSingleton();
container.bind<NonMovableService>().toFactory([](const DIContainer& c) {
    return std::make_unique<NonMovableService>(c.resolve<ILogger>());
});

const auto service = container.resolveUnique<NonMovableService>();
service->run();
```

Use the same approach for constructors with default arguments or other shapes
that automatic constructor detection cannot handle reliably.

### Factory classes with injected dependencies

The container can resolve a factory class and invoke a selected member function:

```cpp
class GreetingServiceFactory final
{
public:
    explicit GreetingServiceFactory(std::shared_ptr<ILogger> logger)
        : logger(std::move(logger))
    {
    }

    std::unique_ptr<IGreetingService> createUnique()
    {
        return std::make_unique<GreetingService>(logger);
    }

    std::shared_ptr<IGreetingService> createShared()
    {
        return std::make_shared<GreetingService>(logger);
    }

    IGreetingService* createRaw()
    {
        return new GreetingService(logger);
    }

private:
    std::shared_ptr<ILogger> logger;
};
```

```cpp
DIContainer container;
container.bind<ILogger>().to<ConsoleLogger>().asSingleton();
container.bind<IGreetingService>().toFactory<GreetingServiceFactory, &GreetingServiceFactory::createUnique>();

const auto service = container.resolveUnique<IGreetingService>();
service->greet(L"injected factory class");
```

The other two method registrations, used instead of the one above, are:

```cpp
DIContainer container;
container.bind<ILogger>().to<ConsoleLogger>().asSingleton();
container.bind<IGreetingService>()
        .toFactory<GreetingServiceFactory, &GreetingServiceFactory::createShared>()
        .asSingleton();

const auto service = container.resolve<IGreetingService>();
service->greet(L"shared factory method");
```

```cpp
DIContainer container;
container.bind<ILogger>().to<ConsoleLogger>().asSingleton();
container.bind<IGreetingService>().toFactory<GreetingServiceFactory, &GreetingServiceFactory::createRaw>();

const auto service = container.resolveUnique<IGreetingService>();
service->greet(L"raw factory method");
```

The member signature must take no arguments, be non-const, and return exactly
`std::unique_ptr<I>`, `std::shared_ptr<I>`, or `I*` for the bound interface `I`.
A method returning `std::unique_ptr<Implementation>` is not the same signature;
use a callable adapter instead.

The factory itself is obtained with `resolve<Factory>()`, so its constructor
dependencies are injected. A concrete factory needs no binding unless you want
custom construction or a singleton factory. An abstract factory needs its own
implementation binding.

Without a singleton/shared-instance factory binding, the factory object is not
retained after the member call. Products must not borrow its short-lived state.
If they depend on factory-owned state, give that state an appropriate retained
owner. Singleton factories and singleton products are separate registrations.

## Multiple implementations

`bindMulti<I>()` appends implementations or factories for a collection:

```cpp
DIContainer container;
container.bindMulti<ILogger>().to<ConsoleLogger>().toFactory([](const DIContainer&) {
    return std::make_unique<ConsoleLogger>();
});

const auto loggers = container.resolveAll<ILogger>();

for (const auto& logger : loggers) {
    logger->log(L"multibinding");
}
```

The type-bound implementation and factory result remain independently owned.
Multifactory callables can return owning raw pointers, default-deleter unique
pointers, or shared pointers. They must be copyable and const-invocable through
the stored capture; there is no move-only callable overload for multibindings.

`resolveAll<I>()`:

- Invokes each multibinding factory on every call and returns shared owners.
- Preserves the stored registration order. Cross-module registration order is
  still subject to static initialization order.
- Returns an empty vector when no multibindings exist.
- Does not consult single bindings, shared instances, or their singleton caches.

There is no `.asSingleton()` builder for multibindings. A type-bound multibinding
creates new objects on each resolution; a custom factory may return an owner it
already retains.

### Injecting a collection

```cpp
class BroadcastService final
{
public:
    explicit BroadcastService(std::vector<std::shared_ptr<ILogger>> loggers)
        : loggers(std::move(loggers))
    {
    }

    void broadcast(const std::wstring& message) const
    {
        for (const auto& logger : loggers) {
            logger->log(message);
        }
    }

private:
    std::vector<std::shared_ptr<ILogger>> loggers;
};
```

```cpp
DIContainer container;
container.bindMulti<ILogger>().to<ConsoleLogger>();
container.bindMulti<ILogger>().to<ConsoleLogger>();

const auto service = container.resolveUnique<BroadcastService>();
service->broadcast(L"injected collection");
```

A single binding and multibindings for the same interface can coexist. They serve
different requests: `resolve<I>()` uses the single binding, while `resolveAll<I>()`
uses only the multibindings. Duplicate checks for single bindings do not prevent
appending multibindings.

## Resolution rules

Registration does not mean every resolution API uses that registration.

| Registration for `T` | `resolve<T>()` | `resolveUnique<T>()` | `resolvePtr<T>()` |
| --- | --- | --- | --- |
| Type binding, including a concrete self-binding | Factory result; cached if singleton. | Fresh result unless singleton. | Singleton only. |
| Unique-result factory | Converts result to shared ownership. | Unique factory result. | Rejected: no singleton chaining. |
| Shared-result factory | Shared factory result; cached if singleton. | Rejected. | Singleton only. |
| Owning raw-result factory | Adopts result; cached if singleton. | Adopts result unless singleton. | Singleton only. |
| Borrowed mutable instance | Not used.* | Not used.* | Borrowed pointer. |
| Borrowed const instance/reference | Not used.* | Not used.* | `const T*` access; mutable access rejected. |
| Shared existing instance | Existing shared owner. | Not used.* | Borrowed pointer. |
| Multibindings only | Not used.* | Not used.* | Not used; throws. |
| No registration, supported concrete type | Automatic construction. | Automatic construction. | Throws: no retained owner. |

*For these unused registration kinds, a concrete type may still be automatically
constructed as a different object. An abstract or unsupported type throws.
For example, registering a raw concrete instance does not make `resolve<T>()`
return an owning pointer to that instance.

`create<T>()` and `createUnique<T>()` always construct the requested concrete type
directly, ignoring its own registration and singleton status. Their constructor
dependencies still dispatch through the injection rules. `resolveAll<T>()` only
uses multibindings.

### Lookup order

- `resolve<T>()`: shared instances, cached singletons, single factory binding,
  then automatic concrete construction.
- `resolveUnique<T>()`: reject singleton-marked types; use a compatible unique
  factory, or automatically construct when no single factory is registered.
- `resolvePtr<T>()`: mutable instances, const instances with const access checks,
  shared instances, cached singletons, then singleton factory resolution.
- `resolveAll<T>()`: the registered multibinding factories, in stored order.

Single bindings cannot overwrite each other: type factories, callable/member
factories, raw instances, const instances, and shared instances all participate
in duplicate-registration checks. Use a different container for different single
bindings.

## Checking registrations with hasBinding

`hasBinding<T>()` answers a narrow question:

> Does this container have an explicitly registered single-object factory for `T`?

It is not a general "can resolve" check and does not inspect the object graph.

| Registration/situation | Result |
| --- | --- |
| `bind<T>().to<Implementation>()` | `true` |
| The same type binding chained with `.asSingleton()` | `true` |
| `bind<T>().asSingleton()` | `true` |
| Any supported single callable/member factory registration | `true` |
| `bind<T>().to(pointer)`, `.to(reference)`, or `.to(sharedPointer)` | `false` |
| `bindInstance<T>(pointer)` | `false` |
| `bindMulti<T>().to<Implementation>()` or `.toFactory(...)` | `false` |
| Automatically constructible unregistered concrete type | `false`, even after resolving it |

```cpp
DIContainer container;
container.bind<ILogger>().to<ConsoleLogger>().asSingleton();
container.bind<IGreetingService>().to<GreetingService>();

std::wcout << std::boolalpha
          << container.hasBinding<IGreetingService>() << L'\n'
          << container.hasBinding<GreetingService>() << L'\n'
          << container.hasBinding<std::shared_ptr<IGreetingService>>() << L'\n';
```

This prints `true`, `false`, `false`. Binding an interface does not bind its
implementation type or smart-pointer wrapper type.

```cpp
ConsoleLogger logger;
DIContainer container;
container.bindInstance<ILogger>(&logger);

std::wcout << std::boolalpha << container.hasBinding<ILogger>() << L'\n';
container.resolvePtr<ILogger>()->log(L"resolvable despite hasBinding being false");
```

This prints `false`, then a log message. Conversely, a factory binding with missing
dependencies still makes `hasBinding<T>()` return `true`.

The check does not invoke factories, create objects, check dependencies, or detect
cycles. Keys use `std::type_index(typeid(T))`; top-level const/reference qualifiers
do not create distinct keys. Smart-pointer wrapper types do, because this check
does not unwrap them.

## Verification and errors

### Explicit startup verification

```cpp
DIContainer container;
container.bind<ILogger>().to<ConsoleLogger>().asSingleton();
container.bind<IGreetingService>().to<GreetingService>();
container.verify();
```

`verify()` invokes every registered single-binding factory once in the current
pass. It can expose missing dependencies or construction failures before first
application use. The composition root calls it after configuring modules.

Important boundaries:

- Verification constructs real objects and can execute factory/constructor side
  effects. Keep irreversible work out of those construction paths.
- It stops at the first exception; it is not a report of every error.
- It does not validate multibindings, borrowed/shared instance entries, or every
  unregistered concrete type that an application might later request.
- It directly invokes each top-level factory instead of calling `resolve<T>()`
  for that entry. The top-level result is discarded, even for a singleton-marked
  binding. Resolving dependencies inside a factory may populate singleton caches.
  Do not assume verification constructs every singleton exactly once.
- Its iteration order is based on the type-indexed binding map, not module
  registration order or an explicit dependency-order traversal.

### Runtime errors and diagnostic context

The container reports its own missing-binding, duplicate-binding, invalid
resolution-mode, const-access, and detected-cycle errors as `std::runtime_error`.
Exceptions from constructors/factories propagate; the container does not
silently substitute a successful-looking default.

Automatic constructor injection adds context naming the parent being constructed
when it propagates a dependency's `std::runtime_error`. Type names come from
`typeid(...).name()` and depend on the compiler.

A detected circular-resolution example:

```cpp
DIContainer container;
container.bind<ILogger>().toFactory([](const DIContainer& c) -> std::shared_ptr<ILogger> {
    return c.resolve<ILogger>();
});

try {
    container.resolve<ILogger>();
} catch (const std::runtime_error& e) {
    std::cerr << e.what() << '\n';
}
```

`create()` tracks active concrete construction and `resolve()` tracks active
shared resolution. Raw singleton resolution routes through `resolve()`.
**Cycle detection is not universal:** `resolveUnique()` and `resolveAll()` have
no independent active-resolution guard. A recursive custom factory using only
those paths can recurse unchecked unless it reaches a guarded construction or
shared-resolution path. Do not rely on detection to make a cyclic graph valid.

### Compile-time failures

Unsupported or ambiguous automatic constructor shapes can fail compilation,
not throw a runtime exception. Use one accessible injectable constructor without
defaulted arguments. The current detector selects the lowest matching arity and
checks the next arity for ambiguity; it does not fully analyze arbitrary overload
sets. Use an explicit factory when automatic detection is unsuitable.

## Background work with AsyncResult

The optional async helpers run work on a background thread and deliver success/error callbacks on the
main thread. They are header-only, C++17, and independent of the DI container. No dispatcher argument or
DI registration is required for the default API.

The DI container itself is still **not thread-safe**. Resolve everything on the main thread, capture the
resolved objects in the worker lambda, and never call the container from a worker.

### The pieces

- [IMainThreadQueue](include/Threading/IMainThreadQueue.h): the interface for posting callbacks, synchronizing with
  the main thread, and checking thread affinity. Implement it to integrate a framework's event loop.
- [MainThreadQueue](include/Threading/MainThreadQueue.h): the application-wide facade used by default. Initialize it
  on the main thread with the built-in queue or a custom implementation.
- [MainThreadDispatcher](include/Threading/MainThreadDispatcher.h): the built-in thread-safe queue implementing
  `IMainThreadQueue`. Explicit
  instances remain available for tests or separate queues; their constructing thread owns callback delivery.
- [AsyncResult](include/Async/AsyncResult.h): `AsyncResult<T>([] { return value; })` starts the work with
  `std::async`. `AsyncResult<T>(std::move(future))` wraps an existing `std::future<T>`.
- [AsyncException](include/Async/AsyncException.h): the error type given to `onError` handlers. `what()` returns
  UTF-8 text.

### Initialize once on the main thread

C++17 has no built-in main-thread callback scheduler. The application initializes the shared queue
before creating async results and pumps it from its main/UI loop:

```cpp
MainThreadQueue::initialize();
```

Calling the default constructors or queue methods before initialization throws `std::logic_error`.
Initialization does not happen implicitly on a worker thread. Calling `initialize()` again on the same
thread is harmless; doing so on another thread throws. C++17 cannot identify the actual application's
main thread, so the application must make this initial call from `main()` or its UI startup.

### Using it from a service

```cpp
class ReportService final
{
public:
	explicit ReportService(std::shared_ptr<ILogger> logger)
		: logger(std::move(logger))
	{
	}

	AsyncResult<int> countPagesAsync(const int documentSize) const
	{
		return AsyncResult<int>([logger = logger, documentSize]() {
			// Runs on a background thread: use only captured copies.
			MainThreadQueue::synchronize([logger]() { logger->log(L"Counting pages..."); });

			if (documentSize < 0) {
				throw std::invalid_argument("The document size cannot be negative.");
			}

			return (documentSize + 499) / 500;
		});
	}

private:
	std::shared_ptr<ILogger> logger;
};
```

### Consuming the result

```cpp
auto pages = reportService->countPagesAsync(1200);
pages
	.then([logger](const int count) { logger->log(L"Pages: " + std::to_wstring(count)); })
	.onError([](const AsyncException& e) { std::cerr << e.what() << '\n'; });

// Console example: keep pumping until this operation's callback is delivered.
while (pages.pending()) {
	MainThreadQueue::waitForPending(std::chrono::milliseconds(100));
	MainThreadQueue::processPending();
}
```

- In a GUI, call `MainThreadQueue::processPending()` from a main-thread timer or message-loop hook instead
  of blocking the UI in the console loop above. `waitForPending(timeout)` is for console loops.
- With the built-in queue, `then` and `onError` callbacks run inside `processPending()`, only on the
  queue's owning thread. With a custom queue, its event loop delivers them on that thread.
- Register `then` and `onError` on that same thread. Registration or pumping from another thread throws
  `std::logic_error`, without consuming the result or removing queued tasks.
- Register `onError` right after `then`. A failure with no handler is silently dropped.
- Fire-and-forget works: callbacks are still delivered if the `AsyncResult` handle is discarded.
- `await()` blocks and returns the value, or rethrows the worker's exception. Do not use it on the UI thread.
- `pending()` is true from `then()` until the callback has been delivered.
- The whole example is [examples/AsyncMain.cpp](examples/AsyncMain.cpp); the tests are in
  [tests/AsyncResultTests.cpp](tests/AsyncResultTests.cpp).

### Calling main-thread code from the worker (synchronize)

`MainThreadQueue::synchronize(task)` is the equivalent of `TThread::Synchronize(nullptr, task)`. Called
from a worker, it queues the task for the main thread and **blocks the worker** until the main thread has
run it, so the worker can safely use main-thread-only objects (UI, a non-thread-safe logger) and
continue afterwards. It is useful inside the lambda given to `AsyncResult`
([examples/ReportService.h](examples/ReportService.h)):

```cpp
AsyncResult<int> countPagesAsync(const int documentSize) const
{
	return AsyncResult<int>([logger = logger, documentSize]() {
		// Worker thread: waits here until the main thread has run the lambda.
		MainThreadQueue::synchronize([logger]() {
			logger->log(L"Counting pages...");
		});

		return (documentSize + 499) / 500;
	});
}
```

- On the main thread the task runs immediately, inline (as `Synchronize` does).
- If the task throws, the exception is rethrown in the calling worker, like the RTL.
- The built-in queue needs the main thread to keep pumping `MainThreadQueue::processPending()`; a custom
  queue needs its own event loop to keep running. If the main thread never
  pumps, or blocks in `await()` or `std::future::get()` while a worker waits in `synchronize()`, both
  threads wait forever. This is the same deadlock risk as `TThread::Synchronize`.
- Use `post` instead when the worker must not wait (fire-and-forget, like `TThread::Queue`).
- `then()`/`onError()` callbacks already run on the main thread; `synchronize` is only for code that must
  run on the main thread **in the middle of** background work.
- Like all worker code, capture copies or owners; do not touch the DI container from the worker.

### Replacing the main-thread queue (for example, with TThread)

`AsyncResult` depends on `IMainThreadQueue`, not the concrete dispatcher. The interface has three
operations:

- `post(task)`: thread-safe, always enqueue (even on the main thread), then execute the task once on the
  owning thread. Do not silently drop tasks or run callbacks inline on a worker.
- `synchronize(task)`: thread-safe, block until the owner thread finishes the task; run inline when
  already on that thread. Rethrow task exceptions in the calling thread.
- `requireOwnerThread() const`: throw `std::logic_error` when called from another thread.

There are deliberately no manual pumping methods in the interface: native frameworks already have
their own event loops.

The optional [TThreadMainThreadQueue](examples/TThreadMainThreadQueue.h) adapter demonstrates a
C++Builder implementation using the Embarcadero RTL:

- `post` calls `TThread::ForceQueue(nullptr, task)`.
  [ForceQueue](https://docwiki.embarcadero.com/Libraries/Athens/en/System.Classes.TThread.ForceQueue)
  is used instead of `Queue`, because `Queue` can execute immediately when called on the main thread.
- `synchronize` calls `TThread::Synchronize(nullptr, task)` from workers, preserving C++ exceptions for
  rethrow in the caller, and executes inline on the main thread.
- The constructor records the owner thread, so create and install the adapter on the actual main thread.

Bind your implementation and install the resolved interface **once during main-thread startup**, before
creating async operations:

```cpp
#include "TThreadMainThreadQueue.h"

container.bind<IMainThreadQueue>().toFactory([](const DIContainer&) {
	return std::make_shared<TThreadMainThreadQueue>();
}).asSingleton();

MainThreadQueue::initialize(container.resolve<IMainThreadQueue>());
```

Then the usual API stays unchanged:

```cpp
AsyncResult<int> result([]() {
	int value = 0;

	MainThreadQueue::synchronize([&value]() {
		value = 42;
	});

	return value;
});

result.then([](const int value) {
	std::wcout << value << L'\n';
}).onError([](const AsyncException& error) {
	std::cerr << error.what() << '\n';
});
```

With the adapter installed, both the synchronization and the result callbacks use `TThread`. Keep the
normal VCL/FireMonkey message loop running; do **not** block it in an `await()`, `join()`, or a
`while (result.pending())` loop. A non-GUI RTL application must arrange main-thread `CheckSynchronize`
processing itself.

`MainThreadQueue::queue()` returns shared ownership of the installed interface. `post()` and
`synchronize()` use that same instance. Binding alone is not enough: the explicit `initialize(resolvedQueue)`
step connects DI to the facade without making `AsyncResult` look up a container from background threads.
DI remains optional; you can also install `std::make_shared<YourMainThreadQueue>()` directly.

Repeated initialization with the same instance is harmless on its owning thread; installing a different
instance throws `std::logic_error`, and null throws `std::invalid_argument`. Calling parameterless
`initialize()` after installing a custom queue retains it, rather than switching back to the built-in one.
Resolve and install the queue on the main thread, and keep its event loop and callback dependencies alive
until all async work finishes.

For custom implementations, `MainThreadQueue::dispatcher()`, `processPending()`, `hasPending()`, and
`waitForPending()` throw `std::logic_error`: they are conveniences for the built-in queue selected by
parameterless `initialize()`, not a second queue alongside the custom one. Use your implementation's
event loop instead.

The adapter is an optional example, not part of the portable build. It requires a C++17-capable
C++Builder with `TThread::ForceQueue`; it has not been compiled or runtime-tested with C++Builder here.
The portable library does not include or depend on Embarcadero headers.

### Explicit queues and optional DI integration

The original constructors remain source-compatible when you want an independent built-in queue:

```cpp
const auto dispatcher = std::make_shared<MainThreadDispatcher>();
AsyncResult<int> result(dispatcher, [] { return 42; });
result.then([](const int value) { std::cout << value << '\n'; });

while (result.pending()) {
	dispatcher->waitForPending(std::chrono::milliseconds(100));
	dispatcher->processPending();
}
```

Construct the dispatcher on the thread that will register and process callbacks. Explicit constructors
accept `std::shared_ptr<IMainThreadQueue>`, so the same overloads also work with custom implementations.
They do not require `MainThreadQueue::initialize()` and use the supplied queue rather than the installed
one. If worker code needs `synchronize()` on that explicit queue, capture its shared pointer and call
`queue->synchronize(...)` instead of the global facade.

DI registration is **optional**, not necessary for async work. If other services need the default
queue injected, register the existing shared interface after initialization:

```cpp
container.bind<IMainThreadQueue>().to(MainThreadQueue::queue());
```

This shares the same queue rather than creating a second one. Existing concrete bindings using
`container.bind<MainThreadDispatcher>().to(MainThreadQueue::dispatcher())` still work with the built-in
default. For an independent DI-managed singleton, use a shared-pointer factory; `MainThreadDispatcher`
and the supplied RTL adapter are non-movable, so use factories rather than `to<Implementation>()`.
The self-binding
`bind<MainThreadDispatcher>().asSingleton()` shorthand cannot construct it:

```cpp
container.bind<IMainThreadQueue>().toFactory([](const DIContainer&) {
	return std::make_shared<MainThreadDispatcher>();
}).asSingleton();
```

### Rules and caveats

- A result can be consumed once (`then` or `await`). A second use, or using a default-constructed
  result, throws `AsyncException`.
- `void` results are not supported. `T` may be move-only.
- With the built-in queue, a callback that throws propagates out of `processPending()`; the remaining
  queued tasks stay queued. A custom event loop must provide appropriate callback error handling.
- With the built-in queue, tasks posted while `processPending()` runs wait for the next call.
- Custom queues must accept callbacks until all outstanding work is drained. Enqueue failures must be
  reported, not swallowed; an exception from `post()` in the detached async waiter is unhandled and
  terminates the process, including allocation failures with the built-in queue.
- Destroying the last handle to an unconsumed result blocks until its work finishes (`std::async` behavior).
- Waiter threads are detached and not joined at shutdown. Stop launching work, wait for every operation's
  callback or `await()` to finish, and keep callback dependencies alive until then. An empty queue
  (`hasPending() == false`) does not prove shutdown is safe: workers may not have posted their results yet.
- The default queue is retained until application shutdown and cannot be replaced or reset. Do not use it
  from static destructors. Async operations retain shared ownership of their dispatcher.
- Callbacks capture by value or by owners (`shared_ptr`); a callback capturing a dead `this` or reference is
  a use-after-free.
## Build and integration

### Build the supplied example and tests

Requirements:

- A C++17 compiler with RTTI and exceptions enabled.
- CMake 3.20+ and a CMake-supported build tool for the supplied project.
- The compiler's normal standard-library runtime available when executing binaries.

```sh
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Run `tiny-di-example` and `tiny-di-async-example` from the build directory. Multi-configuration generators
such as Visual Studio place it in the configuration subdirectory, for example
`build/Release`. To omit the integration-test target, configure with
`-DBUILD_TESTING=OFF`; the example is still built.

The project has been locally verified using LLVM-MinGW Clang 23.1.6 in C++17 mode.
This is not a claim that every other compiler/toolchain has been tested.

### Header layout

Public headers are grouped by responsibility:

```text
include/
  Async/
    AsyncException.h
    AsyncResult.h
  DI/
    CompositionRoot.h
    DIContainer.h
    DIModuleRegistry.h
  Threading/
    IMainThreadQueue.h
    MainThreadDispatcher.h
    MainThreadQueue.h
```

Keep [include](include) as the include-directory root and use the grouped paths:

```cpp
#include "DI/DIContainer.h"
#include "Async/AsyncResult.h"
#include "Threading/MainThreadQueue.h"
```

The CMake targets already expose this root. Existing flat includes such as `DIContainer.h`
must be updated to `DI/DIContainer.h`.

### Integrate only the header-only container

Add [include](include) to your include paths and include `DI/DIContainer.h`.
There is no container implementation file to compile or external library to install.

With CMake:

```cmake
add_subdirectory(cpp-tiny-di-container)
target_link_libraries(your-app PRIVATE tiny_di::container)
```

### Integrate modules and the supplied root

The module registry and registrar are also header-only. To use them without the
global root, include `DI/DIModuleRegistry.h` and call
`DIModuleRegistry::instance().configureAll(container)` on your own container.

For the root, also compile [src/CompositionRoot.cpp](src/CompositionRoot.cpp)
and your module source files. The provided CMake target compiles the root for you:

```cmake
add_subdirectory(cpp-tiny-di-container)
target_link_libraries(your-app PRIVATE tiny_di::composition_root)
target_sources(your-app PRIVATE LoggingModule.cpp GreetingModule.cpp)
```

Both target aliases propagate the library's include path and C++17 requirement.
The root target also links the container target. Module sources remain part of
the consuming executable, not the root's static library.

### Integrate the async helpers

Add [include](include) to your include paths and include `Async/AsyncResult.h` and
`Threading/MainThreadQueue.h`.
Initialize the queue on the main thread and pump it there; no async module needs to be registered.
With CMake, link `tiny_di::async`, which adds the include path, C++17 and the platform thread library:

```cmake
add_subdirectory(cpp-tiny-di-container)
target_link_libraries(your-app PRIVATE tiny_di::async)
```

To compile README examples that use the supplied demo types, also add
[examples](examples) to your include paths. The examples' application-specific
interfaces are not part of the container's public library headers.

## API reference

### DIContainer

| API | Purpose |
| --- | --- |
| `bind<I>()` | Returns a single-binding builder referring to this container. |
| `.to<Implementation>()` | Registers an automatically constructed implementation; the same type is allowed for a concrete self-binding. |
| `.to(I*)` | Borrows a mutable instance. |
| `.to(const I*)` / `.to(const I&)` | Borrows a read-only instance. |
| `.to(std::shared_ptr<I>)` | Retains shared ownership of an existing instance. |
| `.toFactory(callable)` | Registers a callable using the supported pointer-result forms. |
| `.toFactory<Factory, &Factory::method>()` | Resolves a factory and invokes a supported member method. |
| `.to<Implementation>().asSingleton()` | Marks the binding for cached shared resolution. |
| `.toFactory(...).asSingleton()` | Marks a shared/raw-result factory binding as singleton. |
| `bind<T>().asSingleton()` | Registers a concrete self-binding as singleton. |
| `bindMulti<I>()` | Returns a multibinding builder. |
| `.to<Implementation>()` / `.toFactory(callable)` on that builder | Appends a multibinding; type/factory calls can be chained. |
| `bindInstance<T>(T*)` | Borrows an instance, preserving constness when `T` is const. |
| `create<T>()` / `createUnique<T>()` | Constructs the concrete type directly as a value/unique owner. |
| `resolve<T>()` / `resolveUnique<T>()` | Resolves compatible shared/unique ownership. |
| `resolvePtr<T>()` | Resolves borrowed access with a retained owner. |
| `resolveAll<T>()` | Resolves multibindings into shared owners. |
| `hasBinding<T>()` | Checks only the single-factory map. |
| `verify()` | Executes the registered single-binding factories. |

### CompositionRoot, DIModuleRegistry, and DIModuleRegistrar

| API | Purpose |
| --- | --- |
| `appInjector()` | Returns the override container if set; otherwise lazily initializes and returns the root's container. |
| `CompositionRoot::getInstance()` | Returns the borrowed initialized root pointer. |
| `CompositionRoot::deleteInstance()` | Destroys the normal root; does not clear the module registry or override. |
| `CompositionRoot::injector()` | Returns a borrowed container reference. |
| `CompositionRoot::configure()` | Runs module configurators against its container. |
| `CompositionRoot::setAppInjector(DIContainer*)` | Sets/resets a borrowed override. |
| `CompositionRoot::appInjectorOverride` | Public storage for that override; prefer the setter. |
| `DIModuleRegistry::instance()` | Returns the application-wide registry reference. |
| `DIModuleRegistry::add(Configurator)` | Appends a `std::function<void(DIContainer&)>`. |
| `DIModuleRegistry::configureAll(DIContainer&)` | Executes the stored callbacks; does not verify automatically. |
| `DIModuleRegistrar(Configurator)` | Registers a callback when the registrar is constructed. |

### Async helpers

| API | Purpose |
| --- | --- |
| `IMainThreadQueue` | Interface: thread-safe `post(task)`, `synchronize(task)`, and `requireOwnerThread() const`. |
| `MainThreadQueue::initialize()` | Initializes the built-in queue on the main thread if none is installed; repeated calls retain the current implementation. |
| `MainThreadQueue::initialize(queue)` | Installs a shared `IMainThreadQueue` on its owner thread; rejects null or replacement of an initialized queue. |
| `MainThreadQueue::queue()` | Returns shared ownership of the installed interface; throws before initialization. |
| `MainThreadQueue::dispatcher()` | Returns the built-in default dispatcher; throws before initialization or with a custom implementation. |
| `MainThreadQueue::post(task)` | Thread-safe; posts through the installed interface. |
| `MainThreadQueue::synchronize(task)` | `TThread::Synchronize` equivalent: runs the task on the main thread and blocks the caller until done; inline on the main thread; rethrows task exceptions in the caller. |
| `MainThreadQueue::processPending()` | Processes the built-in queue on its initializing thread; throws on another thread or with a custom queue. |
| `MainThreadQueue::hasPending()` / `waitForPending(timeout)` | Built-in queue only: checks/waits for tasks without running callbacks; throws with a custom queue. |
| `MainThreadDispatcher::post(task)` | Thread-safe; queues a task. |
| `MainThreadDispatcher::synchronize(task)` | Blocks until the owning thread has run the task (inline on the owning thread). |
| `MainThreadDispatcher::processPending()` | Runs tasks queued at call start on its constructing thread; returns the count. |
| `MainThreadDispatcher::hasPending()` | Reports whether tasks are queued. |
| `MainThreadDispatcher::waitForPending(timeout)` | Blocks until a task is queued or the timeout expires. |
| `MainThreadDispatcher::requireOwnerThread()` | Throws `std::logic_error` if called from a thread other than its constructing thread. |
| `AsyncResult<T>(callable)` | Runs the callable with `std::async`, using the installed queue interface. |
| `AsyncResult<T>(std::future<T>&&)` | Wraps a future, using the installed queue interface. |
| `AsyncResult<T>(queue, callable)` | Runs the callable with `std::async`; accepts shared `IMainThreadQueue`, rejects null with `std::invalid_argument`. |
| `AsyncResult<T>(queue, std::future<T>&&)` | Wraps an existing future using the supplied shared interface. |
| `.then(callback)` / `.onError(callback)` | Delivers the value/`AsyncException` through the selected queue. |
| `.await()` | Blocks and returns the value or rethrows. |
| `.pending()` | True between `then()` and callback delivery. |
| `AsyncException` | `std::runtime_error` subclass; `what()` is UTF-8. |

## Limits and lifetime precautions

- Constructor detection/expansion is hardcoded for zero through ten parameters.
  `DI_MAX_CTOR_PARAMS` defaults to ten, but currently only participates in the
  ambiguity check: changing it does not extend or reduce the hardcoded detection
  range. Leave its default when using the supplied implementation.
- Automatic owned construction requires a suitable move/copy-from-rvalue operation
  to place a constructed value into its allocation. Use direct custom factories
  for non-movable types.
- The specialized injection forms use default-deleter `std::unique_ptr<T>` and
  default-allocator `std::vector<std::shared_ptr<T>>`. Other ownership wrappers,
  custom unique deleters, arbitrary containers, and general reference injection
  are not additional built-in dispatch forms.
- A container is implicitly copyable/movable, but copying is not a child-scope or
  deep-clone operation. Existing shared instances, cached singleton owners, and
  captured shared factory state can remain shared between copies; borrowed
  addresses are copied too. Prefer independently configured containers for
  isolation. Builders borrow their original container and must not outlive it.
- Container caches and active-resolution tracking mutate during resolution even
  through const methods. Containers, the global root/override, and the module
  registry are not thread-safe. Confine access to one thread or synchronize
  externally; services need their own concurrency guarantees.
- Borrowed instances and pointers must outlive all consumers. Owning results can
  outlive a container only if their complete dependency graph retains suitable
  owners and does not depend on destroyed borrowed resources.
- There are no child scopes, rebinding, automatic shutdown callbacks, or explicit
  dependency-based destruction ordering. Avoid accessing the global injector
  from static destructors. Release services requiring external resources before
  tearing down those resources.
- Factories must not introduce competing owners for one raw object. Do not use an
  owning raw factory for a borrowed/framework-owned object, and do not return null
  where a consumer requires a usable dependency.

## License

[MIT](LICENSE).
