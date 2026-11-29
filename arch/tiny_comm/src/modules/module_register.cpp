#include <memory>

#include "core/module.hpp"
#include "core/registry.hpp"

namespace comm {

std::unique_ptr<IModule> createEchoModule();
std::unique_ptr<IModule> createHeartbeatModule();

void registerBuiltinModules() {
#if defined(COMM_REG_MODE_EXPLICIT)
    auto& reg = ModuleRegistry::instance();
    reg.registerFactory(&createEchoModule);
    reg.registerFactory(&createHeartbeatModule);
#endif
}

} // namespace comm
