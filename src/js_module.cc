#include <rime/common.h>
#include <rime/component.h>
#include <rime/registry.h>
#include <rime/service.h>
#include <rime_api.h>

#include <filesystem>
#include <memory>

#include "gear/js_filter.h"
#include "gear/js_processor.h"
#include "gear/js_segmentor.h"
#include "gear/js_translator.h"
#include "host.h"

namespace {

using namespace rime;

an<js::Host> g_host;

template <typename T>
class JsComponent : public T::Component {
public:
    explicit JsComponent(an<js::Host> host) : host_(std::move(host)) {}

    T* Create(const Ticket& ticket) override {
        // Rime hands the component the rest of the prescription as the name
        // space, so "module@alias" still has to be split. The module is the
        // first part; the optional second part is the instance alias, the way
        // a native gear's alias becomes its config section.
        std::string module = ticket.name_space;
        std::string alias;
        const size_t separator = module.find('@');
        if (separator != std::string::npos) {
            alias = module.substr(separator + 1);
            module.resize(separator);
        }
        Ticket namespaced(ticket.engine, alias, module);
        return new T(namespaced, host_);
    }

private:
    an<js::Host> host_;
};

// Components that resolve to no file fall back to named exports of rime.js, so
// a single script can still define several of them.
void LoadSharedNamespace(js::Host* host) {
    const auto& deployer = Service::instance().deployer();
    for (const auto& directory :
         {deployer.user_data_dir, deployer.shared_data_dir}) {
        const auto file = directory / "rime.js";
        std::error_code error;
        if (!std::filesystem::is_regular_file(file, error)) {
            continue;
        }
        try {
            host->runtime()->SetSharedNamespace(
                host->runtime()->EvaluateModule(file));
            LOG(INFO) << "js: loaded " << file;
        } catch (const std::exception& error) {
            LOG(ERROR) << "js: failed to load " << file << ": " << error.what()
                       << js::ErrorStack(error);
        }
        return;
    }
}

void rime_js_initialize() {
    LOG(INFO) << "registering components from module 'js'.";

    const auto& deployer = Service::instance().deployer();
    g_host = std::make_shared<js::Host>();
    g_host->runtime()->SetSearchPaths(
        {deployer.user_data_dir / "js", deployer.shared_data_dir / "js"});
    LoadSharedNamespace(g_host.get());

    Registry& registry = Registry::instance();
    registry.Register("js_processor", new JsComponent<js::JsProcessor>(g_host));
    registry.Register("js_translator",
                      new JsComponent<js::JsTranslator>(g_host));
    registry.Register("js_segmentor", new JsComponent<js::JsSegmentor>(g_host));
    registry.Register("js_filter", new JsComponent<js::JsFilter>(g_host));
}

void rime_js_finalize() {
    LOG(INFO) << "finalizing module 'js'.";
    g_host.reset();
}

}  // namespace

RIME_REGISTER_MODULE(js)
