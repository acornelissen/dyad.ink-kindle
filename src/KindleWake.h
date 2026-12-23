#pragma once

// Kindle: wakes the main loop when the web server has work for it.
// From chamnit/crosspoint-kindle ceb7360, made header-only so the server
// tests and fuzz harnesses need no extra source file.
//
// The firmware's file transfer and Calibre screens ask the main loop not to
// pause (skipLoopDelay), and each pass calls handleClient() 80-500 times: on
// the ESP32 that is how requests get served quickly. This port's web server
// and WebSocket server read the network on their own threads and only queue
// work for the main loop, so the passes found nothing to do and still cost
// CPU (Kindle 7th gen log, issue #9 upstream). Instead the main loop waits for
// this notifier, input or a short timeout (HalGPIO.cpp kindleBusyWait).
#include <fcntl.h>
#include <unistd.h>

#include <atomic>

namespace kindle_wake {

// A non-blocking pipe (upstream used an eventfd, which macOS lacks for the
// host tests): [0] becomes readable after notify(). -1 if unavailable.
inline const int* pipeFds() {
  static int fds[2] = {-1, -1};
  static const bool made = [] {
    if (pipe(fds) != 0) return false;
    for (int f : fds) {
      fcntl(f, F_SETFL, fcntl(f, F_GETFL) | O_NONBLOCK);
      fcntl(f, F_SETFD, FD_CLOEXEC);
    }
    return true;
  }();
  return made ? fds : nullptr;
}
inline int fd() {
  const int* p = pipeFds();
  return p ? p[0] : -1;
}

// Called by the server threads after queueing a request or WebSocket event.
inline void notify() {
  const int* p = pipeFds();
  if (!p) return;
  const char one = 1;
  ssize_t ignored = write(p[1], &one, 1);  // a full pipe is already readable
  (void)ignored;
}

// Clears the readable state before the main loop handles the queues.
inline void drain() {
  const int f = fd();
  if (f < 0) return;
  char buf[256];
  while (read(f, buf, sizeof(buf)) > 0) {
  }
}

// Counts HTTP servers whose accept thread runs (begin() to stop()).
inline std::atomic<int>& runningCount() {
  static std::atomic<int> running{0};
  return running;
}
inline void serverStarted() { runningCount().fetch_add(1); }
inline void serverStopped() {
  if (runningCount().fetch_sub(1) <= 0) runningCount().store(0);
}
inline bool serverRunning() { return runningCount().load() > 0; }

}  // namespace kindle_wake
