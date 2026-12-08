#include "host.h"

namespace rime {
namespace js {

Host::Host() {
    Runtime::Access access(&runtime_);
    runtime_.SetBindings(&classes_);
    RegisterRimeModule(runtime_.context(), runtime_.iterator_atom(), &classes_);
}

}  // namespace js
}  // namespace rime
