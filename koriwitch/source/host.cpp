// The host's own logging, for the parts of the host that need to write through
// the same log as everything else (audio.cpp, for one).
//
// What native/ expects of the Rust side -- the local storage store and the
// unimplemented-call recorder -- is provided by the runtime itself
// (`crates/cordial-runtime`: `cordial_local_storage_*` in `bin/load.rs` and
// `cordial_unimplemented_record` in `unimplemented.rs`), not by this host. The
// host only calls into `native/`'s `cordial_*` entry points; it exports none
// of the back-ends the runtime owns. See docs/koriwitch.md.
#include <cstring>

#include "koriwitch_log.h"

extern "C" {
#include "koriwitch.h"
}

extern "C" {
bool koriwitch_log_enabled(int level, const char*) { return level <= KORIWITCH_LOG_INFO; }
void koriwitch_log(int level, const char* target, const char* message) {
    static const char* const names[] = {"", "error", "warn", "info", "debug", "trace"};
    logf_("%s %s: %s", level >= 1 && level <= 5 ? names[level] : "?", target, message);
}
}
