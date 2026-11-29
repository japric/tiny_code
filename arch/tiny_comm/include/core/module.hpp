#ifndef ARCH_COMM_CORE_MODULE_HPP
#define ARCH_COMM_CORE_MODULE_HPP

namespace comm {

class Application;

class IModule {
public:
    virtual ~IModule() = default;

    virtual const char* name() const = 0;
    virtual void onStart(Application& app) = 0;
    virtual void onStop(Application& app) = 0;
};

} // namespace comm

#endif // ARCH_COMM_CORE_MODULE_HPP
