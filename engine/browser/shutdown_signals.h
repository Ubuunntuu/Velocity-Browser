#ifndef VELOCITY_BROWSER_SHUTDOWN_SIGNALS_H_
#define VELOCITY_BROWSER_SHUTDOWN_SIGNALS_H_

#include "base/functional/callback.h"
#include "base/memory/scoped_refptr.h"
#include "base/task/single_thread_task_runner.h"

namespace velocity {

// SIGTERM / SIGINT / SIGHUP (logout, system shutdown, `kill`, Ctrl+C) run
// `shutdown` on `ui_task_runner` instead of killing the process outright, so
// sessions, settings and history finish saving. A second signal kills
// immediately (one shot at graceful shutdown), like Chrome.
//
// The signal handler only write()s the signal number to a pipe
// (async-signal-safe); a small detector thread reads it and posts the task.
void InstallShutdownSignalHandlers(
    base::OnceClosure shutdown,
    scoped_refptr<base::SingleThreadTaskRunner> ui_task_runner);

}  // namespace velocity

#endif  // VELOCITY_BROWSER_SHUTDOWN_SIGNALS_H_
