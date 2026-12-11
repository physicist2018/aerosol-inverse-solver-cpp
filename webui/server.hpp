// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <memory>
#include <string>

#include "session.hpp"

namespace webui {

struct ServerOptions {
  std::string host = "127.0.0.1";
  // 0 selects a free ephemeral port. Any other value is used verbatim.
  int port = 8765;
  std::string staticDir;
};

// Owns a running HTTP server. The server executes on its own thread; `stop()`
// closes the listening socket and joins that thread. `session` passed to
// startServer() must outlive the handle.
class ServerHandle {
 public:
  ServerHandle() = default;
  ~ServerHandle();

  ServerHandle(ServerHandle&&) noexcept;
  ServerHandle& operator=(ServerHandle&&) noexcept;
  ServerHandle(const ServerHandle&) = delete;
  ServerHandle& operator=(const ServerHandle&) = delete;

  bool valid() const noexcept;
  int port() const noexcept;
  void stop();
  // Blocks until the serving thread finishes (normally only after stop()).
  void wait();

 private:
  friend ServerHandle startServer(Session&, const ServerOptions&, std::string&);
  struct Impl;
  explicit ServerHandle(std::unique_ptr<Impl> impl);
  std::unique_ptr<Impl> impl_;
};

// Binds the socket, starts the server thread and returns once it accepts
// connections. With `opts.port == 0` the actual port is available via
// ServerHandle::port(). On failure returns an invalid handle and sets `err`.
ServerHandle startServer(Session& session, const ServerOptions& opts,
                         std::string& err);

// Blocking convenience wrapper used by csolve-web. Returns false (with `err`)
// when the socket cannot be bound.
bool runServer(Session& session, const ServerOptions& opts, std::string& err);

}  // namespace webui
