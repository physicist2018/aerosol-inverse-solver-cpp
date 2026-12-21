// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Transport-neutral dispatcher for the csolve-web JSON API. The HTTP server
// (server.cpp) and the WASM bridge (webui/wasm_api.cpp) both build an
// ApiRequest and call dispatchApi(), so both front-ends share one routing
// table and one response contract.

#include <string>

namespace webui {

class Session;

struct ApiRequest {
  std::string method;  // "GET" or "POST"
  std::string path;    // e.g. "/api/state" (decoded, without the query)
  std::string query;   // raw query string without '?' (URL-encoded)
  std::string body;
};

struct ApiResponse {
  int status = 200;
  std::string contentType = "application/json; charset=utf-8";
  std::string body;    // JSON text
  bool handled = false;
};

// Routes an /api/... request to `session`. Returns true when the path belongs
// to the API (the response is filled in), false otherwise.
bool dispatchApi(Session& session, const ApiRequest& req, ApiResponse& res);

}  // namespace webui
