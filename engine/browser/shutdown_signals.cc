#include "velocity/browser/shutdown_signals.h"

#include <signal.h>
#include <unistd.h>

#include <climits>

#include "base/check.h"
#include "base/logging.h"
#include "base/posix/eintr_wrapper.h"
#include "base/threading/platform_thread.h"

namespace velocity {

namespace {

pid_t g_pipe_pid = -1;
int g_write_fd = -1;

void GracefulShutdownHandler(int signal) {
  // One shot: the next signal of this kind uses the default action (kill).
  struct sigaction action = {};
  action.sa_handler = SIG_DFL;
  sigaction(signal, &action, nullptr);
  // Ignore signals that reach a forked child that inherited the handler.
  if (g_pipe_pid != getpid() || g_write_fd == -1) return;
  static_assert(sizeof(signal) <= PIPE_BUF);  // atomic pipe write
  [[maybe_unused]] ssize_t r =
      HANDLE_EINTR(write(g_write_fd, &signal, sizeof(signal)));
}

class ShutdownDetector : public base::PlatformThread::Delegate {
 public:
  ShutdownDetector(int read_fd,
                   base::OnceClosure shutdown,
                   scoped_refptr<base::SingleThreadTaskRunner> ui)
      : read_fd_(read_fd), shutdown_(std::move(shutdown)), ui_(std::move(ui)) {}

  void ThreadMain() override {
    base::PlatformThread::SetName("VelocityShutdownDetector");
    int signal = 0;
    if (HANDLE_EINTR(read(read_fd_, &signal, sizeof(signal))) !=
        static_cast<ssize_t>(sizeof(signal))) {
      return;
    }
    LOG(WARNING) << "VELOCITY received signal " << signal
                 << ", shutting down gracefully";
    if (!ui_->PostTask(FROM_HERE, std::move(shutdown_))) _exit(1);
    // The browser exits from the UI thread; this thread just waits.
    while (true) sleep(UINT_MAX);
  }

 private:
  const int read_fd_;
  base::OnceClosure shutdown_;
  scoped_refptr<base::SingleThreadTaskRunner> ui_;
};

}  // namespace

void InstallShutdownSignalHandlers(
    base::OnceClosure shutdown,
    scoped_refptr<base::SingleThreadTaskRunner> ui_task_runner) {
  int fds[2];
  if (pipe(fds) != 0) {
    PLOG(ERROR) << "pipe() failed; shutdown signals stay fatal";
    return;
  }
  g_pipe_pid = getpid();
  g_write_fd = fds[1];
  // Lives for the rest of the process (the thread never ends).
  auto* detector = new ShutdownDetector(fds[0], std::move(shutdown),
                                        std::move(ui_task_runner));
  if (!base::PlatformThread::CreateNonJoinable(0, detector)) {
    LOG(ERROR) << "could not start shutdown detector";
    return;
  }
  struct sigaction action = {};
  action.sa_handler = GracefulShutdownHandler;
  for (int sig : {SIGTERM, SIGINT, SIGHUP}) sigaction(sig, &action, nullptr);
}

}  // namespace velocity
