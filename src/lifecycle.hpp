#pragma once
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace rift {
// Log structural state changes only. No raw keycodes, app names, environment
// values or device identifiers; diagnostics are opt-in and off by default.
inline bool trace_lifecycle() {
    const char* value=std::getenv("RIFT_TRACE_LIFECYCLE");
    return value && std::strcmp(value,"1")==0;
}
inline void lifecycle(const char* event) {
    if (trace_lifecycle()) std::fprintf(stderr,"rift-lifecycle %s\n",event);
}
}
