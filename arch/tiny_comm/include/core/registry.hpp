#ifndef ARCH_COMM_CORE_REGISTRY_HPP
#define ARCH_COMM_CORE_REGISTRY_HPP

#include <cstddef>
#include <functional>
#include <memory>
#include <vector>

#include "core/module.hpp"

namespace comm {

class ModuleRegistry {
public:
    using Factory = std::function<std::unique_ptr<IModule>()>;

    static ModuleRegistry& instance();

    void registerFactory(Factory factory);

    template <typename T>
    void registerModule() {
        registerFactory([]() -> std::unique_ptr<IModule> {
            return std::make_unique<T>();
        });
    }

    std::vector<std::unique_ptr<IModule>> createAll() const;
    std::size_t size() const;

    // Test-only helper; call only when no Application instance is running
    void clear();

private:
    ModuleRegistry() = default;
    ModuleRegistry(const ModuleRegistry&) = delete;
    ModuleRegistry& operator=(const ModuleRegistry&) = delete;

    std::vector<Factory> factories_;
};

// Entrypoint implemented in module_register.cpp (active in EXPLICIT mode, no-op in STATIC_AUTO mode)
void registerBuiltinModules();
const char* regModeName();

} // namespace comm

#if defined(COMM_REG_MODE_STATIC_AUTO)
#define COMM_REGISTER_MODULE(ModuleType)                                         \
    namespace {                                                                  \
    struct AutoRegister_##ModuleType {                                           \
        AutoRegister_##ModuleType() {                                            \
            ::comm::ModuleRegistry::instance().registerModule<ModuleType>();     \
        }                                                                        \
    };                                                                           \
    static AutoRegister_##ModuleType g_auto_register_##ModuleType;               \
    }
#else
#define COMM_REGISTER_MODULE(ModuleType)
#endif

#endif // ARCH_COMM_CORE_REGISTRY_HPP
