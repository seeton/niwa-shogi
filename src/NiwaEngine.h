#ifndef NIWA_ENGINE_H
#define NIWA_ENGINE_H

#ifdef __cplusplus
extern "C" {
#endif

/* Synchronous, call off the main thread on one serial queue.
 * evalDir is the absolute bundled eval directory. position must be a valid,
 * application-generated "sfen ... [moves ...]" without a command prefix.
 * The returned UTF-8 string is owned by the engine until the next call.
 * Copy it immediately. Failure returns an "info string error ..." line only. */
const char *niwa_search(const char *evalDir, const char *position, int ms, int multiPV);

#ifdef __cplusplus
}
#endif

#endif
