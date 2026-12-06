#include <rime/common.h>
#include <rime/component.h>
#include <rime/registry.h>
#include <rime/service.h>
#include <rime_api.h>

#include <filesystem>
#include <memory>

#include "gear/quickjs_filter.h"
#include "gear/quickjs_processor.h"
#include "gear/quickjs_segmentor.h"
#include "gear/quickjs_translator.h"
#include "host.h"

namespace {

using namespace rime;

an<js::Host> g_host;

template <typename T>
class QuickJSComponent : public T::Component {
public:
    explicit QuickJSComponent(an<js::Host> host) : host_(std::move(host)) {}

    T* Create(const Ticket& ticket) override { return new T(ticket, host_); }

private:
    an<js::Host> host_;
};

// Components that resolve to no file fall back to named exports of rime.js, so
// a single script can still define several of them.
void LoadLegacyNamespace(js::Host* host) {
    const auto& deployer = Service::instance().deployer();
    for (const auto& directory :
         {deployer.user_data_dir, deployer.shared_data_dir}) {
        const auto file = directory / "rime.js";
        std::error_code error;
        if (!std::filesystem::is_regular_file(file, error)) {
            continue;
        }
        try {
            host->runtime()->SetLegacyNamespace(
                host->runtime()->EvaluateModule(file));
            LOG(INFO) << "quickjs: loaded " << file;
        } catch (const js::Exception& error) {
            LOG(ERROR) << "quickjs: failed to load " << file << ": "
                       << error.what() << error.stack();
        }
        return;
    }
}

void rime_quickjs_initialize() {
    LOG(INFO) << "registering components from module 'quickjs'.";

    const auto& deployer = Service::instance().deployer();
    g_host = std::make_shared<js::Host>();
    g_host->runtime()->SetSearchPaths(
        {deployer.user_data_dir / "js", deployer.shared_data_dir / "js"});
    LoadLegacyNamespace(g_host.get());

    Registry& registry = Registry::instance();
    registry.Register("qjs_processor",
                      new QuickJSComponent<js::QuickJSProcessor>(g_host));
    registry.Register("qjs_translator",
                      new QuickJSComponent<js::QuickJSTranslator>(g_host));
    registry.Register("qjs_segmentor",
                      new QuickJSComponent<js::QuickJSSegmentor>(g_host));
    registry.Register("qjs_filter",
                      new QuickJSComponent<js::QuickJSFilter>(g_host));
}

void rime_quickjs_finalize() {
    LOG(INFO) << "finalizing module 'quickjs'.";
    g_host.reset();
}

}  // namespace

RIME_REGISTER_MODULE(quickjs)
