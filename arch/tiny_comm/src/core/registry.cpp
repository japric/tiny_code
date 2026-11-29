#include "core/registry.hpp"

#include <utility>

namespace comm {

ModuleRegistry& ModuleRegistry::instance() {
    static ModuleRegistry registry;
    return registry;
}

void ModuleRegistry::registerFactory(Factory factory) {
    if (factory) {
        factories_.push_back(std::move(factory));
    }
}

std::vector<std::unique_ptr<IModule>> ModuleRegistry::createAll() const {
    std::vector<std::unique_ptr<IModule>> modules;
    modules.reserve(factories_.size());
    for (const auto& factory : factories_) {
        auto mod = factory();
        if (mod) {
            modules.push_back(std::move(mod));
        }
    }
    return modules;
}

std::size_t ModuleRegistry::size() const {
    return factories_.size();
}

void ModuleRegistry::clear() {
    factories_.clear();
}

const char* regModeName() {
#if defined(COMM_REG_MODE_STATIC_AUTO)
    return "STATIC_AUTO";
#else
    return "EXPLICIT";
#endif
}

} // namespace comm
