#include "host.h"

#include "gear/js_translation_source.h"

namespace rime {
namespace js {

Host::Host() {
    Runtime::Access access(&runtime_);
    classes_ = RegisterRimeModule(runtime_.context());
    RegisterTranslationIterable(runtime_.context(), runtime_.iterator_atom(),
                                &classes_.translation,
                                &classes_.translation_iterator);
}

}  // namespace js
}  // namespace rime
