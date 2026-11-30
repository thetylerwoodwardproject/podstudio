// Small pieces of app state that don't depend on the operating system.
#include <cstdlib>

#include "http_factory.h"

namespace ps {

bool in_demo_mode() { return std::getenv("PODSTUDIO_DEMO") != nullptr; }

}  // namespace ps
