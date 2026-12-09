// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>

#include "session.hpp"

namespace webui {

struct ServerOptions {
  std::string host = "127.0.0.1";
  int port = 8765;
  std::string staticDir;
};

// Blocks while serving. Returns false (with `err`) when the socket cannot be
// bound. Static files are served from `opts.staticDir`; /api/* is handled here.
bool runServer(Session& session, const ServerOptions& opts, std::string& err);

}  // namespace webui
