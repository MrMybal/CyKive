#pragma once

// Set consistently through CyKive's exported CMake targets: public templates share this mode.
// Without them (a build system that compiles the sources itself, as Cyngine does), the trace
// follows CYINSIGHTLIB_ENABLED: on or off for the whole build.
#ifndef CYKIVE_TRACE_ENABLED
#if defined(CYINSIGHTLIB_ENABLED)
#define CYKIVE_TRACE_ENABLED CYINSIGHTLIB_ENABLED
#else
#define CYKIVE_TRACE_ENABLED 0
#endif
#endif

#if CYKIVE_TRACE_ENABLED
#include <CyInsightLib/Macros.hpp>
#if !CYINSIGHTLIB_ENABLED
#error "CYKIVE_TRACE requires an enabled CyInsightLib runtime; use one trace mode across the application"
#endif

namespace cykive::trace {
CYI_VALUE_DEFINE(binaryReadBytes, "CyKive.Binary.ReadBytes", "bytes", UInt64);
CYI_VALUE_DEFINE(binaryWriteBytes, "CyKive.Binary.WriteBytes", "bytes", UInt64);
CYI_VALUE_DEFINE(jsonReadBytes, "CyKive.JSON.ReadBytes", "bytes", UInt64);
CYI_VALUE_DEFINE(jsonWriteBytes, "CyKive.JSON.WriteBytes", "bytes", UInt64);
CYI_COUNTER_DEFINE(errors, "CyKive.Errors", "errors");
} // namespace cykive::trace

#define CYKIVE_TRACE_SCOPE(name) CYI_SCOPE(name)
#define CYKIVE_TRACE_VALUE(metric, value) CYI_VALUE_SET(::cykive::trace::metric, value)
#define CYKIVE_TRACE_ERROR(message)                                                    \
    do {                                                                             \
        CYI_COUNTER_ADD(::cykive::trace::errors, 1);                                   \
        CYI_LOG(Error, "CyKive.Error", message);                                     \
    } while (false)
#else
// No SDK headers, symbols, runtime or evaluation of arguments in ordinary builds.
#define CYKIVE_TRACE_SCOPE(...) ((void)0)
#define CYKIVE_TRACE_VALUE(...) ((void)0)
#define CYKIVE_TRACE_ERROR(...) ((void)0)
#endif
