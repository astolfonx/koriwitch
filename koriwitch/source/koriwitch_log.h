// Log levels for the koriwitch runtime, as the host's koriwitch_log_* entry
// points expect them. The runtime crate (crates/cordial-runtime) declares the
// same numbers; this header is the C-side half of that contract, so a level
// passed across the FFI means the same thing on both sides.
//
// The order is the one every log call uses: a level is enabled when it is at
// or below the threshold the host keeps (koriwitch_log_enabled). INFO is the
// default: error, warn and info are kept, debug and trace are not.
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

enum {
    KORIWITCH_LOG_NONE = 0,
    KORIWITCH_LOG_ERROR = 1,
    KORIWITCH_LOG_WARN = 2,
    KORIWITCH_LOG_INFO = 3,
    KORIWITCH_LOG_DEBUG = 4,
    KORIWITCH_LOG_TRACE = 5,
};

#ifdef __cplusplus
}
#endif
