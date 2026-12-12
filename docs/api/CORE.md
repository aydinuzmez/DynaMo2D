# Foundation core API

The public header is [foundation/core.hpp](../../engine/core/include/foundation/core.hpp).

- Construct an Engine on the session owner thread, optionally with a synchronous LogSink. Start returns a typed result. Stop is idempotent and destruction shuts down a running engine.
- LogRecord carries severity, event name and message. String views are borrowed for the duration of the callback. The engine isolates exceptions from sinks.
- build_info and platform report compile-time metadata. They do not perform hardware detection.
- Stopwatch measures elapsed durations with steady_clock and can be reset. FOUNDATION_ASSERT expresses developer invariants and follows the toolchain's NDEBUG setting.
- Recoverable core conditions use typed statuses or result values. Hosts translate failures to user-facing diagnostics and process exit codes. Assertions are reserved for programmer errors.
