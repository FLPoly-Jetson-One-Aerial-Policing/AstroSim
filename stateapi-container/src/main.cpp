/**
 * @file main.cpp
 * @brief astrosim-stateapi: serves the state API (protocol v1) until SIGTERM or SIGINT.
 *
 * Exit status: 0 after a clean stop, 1 when the port cannot be bound, 2 for invalid configuration.
 */
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>
#include <thread>

#include "astrosim/log/log.hpp"
#include "astrosim/stateapi/server.hpp"
#include "astrosim/stateapi/store.hpp"
#include "config.hpp"

namespace {

// 16 random lowercase hex characters: identifies this run, so subscribers can tell a restart from a reconnect.
std::string make_epoch() {
  std::random_device device;
  std::string epoch;
  for (int i = 0; i < 2; ++i) {
    char chunk[9];
    std::snprintf(chunk, sizeof chunk, "%08x", static_cast<unsigned>(device()));
    epoch += chunk;
  }
  return epoch;
}

}  // namespace

int main() {
  namespace log = astrosim::log;
  const auto config = astrosim::stateapi_container::config_from_env([](const char* name) { return std::getenv(name); });
  if (!config.ok()) {
    log::error("invalid configuration: {}", config.error().detail);
    return 2;
  }
  log::setLevel(config.value().level);

  // Block the signals in every thread (threads inherit the mask), then wait for them on a dedicated one, so that
  // Server::stop() runs in ordinary thread context and never inside a signal handler.
  sigset_t signals;
  sigemptyset(&signals);
  sigaddset(&signals, SIGTERM);
  sigaddset(&signals, SIGINT);
  pthread_sigmask(SIG_BLOCK, &signals, nullptr);

  astrosim::stateapi::Store store(make_epoch());
  astrosim::stateapi::Server server(store, astrosim::stateapi::ServerOptions{});
  const auto start = store.snapshot();

  std::atomic<bool> finished{false};  // listen() has returned
  std::thread watcher([&] {
    int received = 0;
    if (sigwait(&signals, &received) == 0) {
      log::info("received signal {}, stopping", received);
      // A signal that arrives before listen() is serving would be lost, so repeat until listen() has returned.
      while (!finished) {
        server.stop();
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
      }
    }
  });

  log::info("astrosim-stateapi starting: version={} port={} epoch={} protocol={} schema_hash={}",
            ASTROSIM_STATEAPI_VERSION, config.value().port, start.epoch, start.protocol, start.schema_hash);
  const bool served = server.listen(config.value().bind, config.value().port);
  finished = true;

  // If listen() returned on its own (a bind failure), wake the watcher so it can be joined.
  if (!served) {
    log::error("cannot listen on {}:{}", config.value().bind, config.value().port);
    kill(getpid(), SIGTERM);
  }
  watcher.join();
  return served ? 0 : 1;
}
