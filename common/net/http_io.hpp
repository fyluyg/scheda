//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        http_io.hpp
/// \brief       Minimal HTTP/1.1 socket I/O shared by the demo servers.
///
///              One request per connection, keep-alive not supported
///              (Connection: close). Used by both the designer server
///              (designer/server.cpp) and the viewer preview server
///              (demos/viewer/main.cpp); the accept loop that feeds
///              parsed requests to the handlers lives in
///              net/http_server.hpp. URL decoding, MIME typing and the
///              static-file/traversal guard shared by every demo
///              server live here too.
///
/// \version     v0.2.0
/// \author      fylu
/// \date        2026-12-15
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-15 | 0.1.0 | fylu | Promoted from designer/http_io.hpp (designer + viewer share it)
/// 2026-12-18 | 0.2.0 | fylu | percent_decode / mime_of / safe_rel_path /
///                           try_send_file promoted from the demo servers
//********************************************************************
#ifndef SCHEDA_NET_HTTP_IO_HPP
#define SCHEDA_NET_HTTP_IO_HPP

#include <cstddef>
#include <map>
#include <string>

namespace scheda
{
namespace net
{

/// Upper bound for one request (headers + body).
extern const std::size_t kMaxRequest;

/// A parsed HTTP/1.1 request: method, path, headers and (optional) body.
struct http_request
{
    std::string method;
    std::string path;
    std::map<std::string, std::string> headers;
    std::string body;
};

/// Strip ASCII spaces/tabs/CR from both ends.
std::string trim(const std::string &s);

/// Read one HTTP request (headers + Content-Length body) from a socket.
/// Returns false on EOF, malformed framing or size overflow.
bool read_request(int fd, http_request &req);

/// Send `data` to the socket, looping over partial writes.
void send_all(int fd, const std::string &data);

/// Send a complete HTTP response (status line + Content-Type +
/// Content-Length + body) and close-ready framing. `origin` is the
/// request's Origin header (may be null): it is echoed back as
/// Access-Control-Allow-Origin only when it names a loopback page;
/// any other cross-origin page receives no CORS header, so browsers
/// refuse to expose the response to it.
void send_response(int fd, int status, const char *reason,
                    const char *content_type, const std::string &body,
                    const char *origin = nullptr);

/// Percent-decode %XX escapes in a URL path; a malformed escape (or a
/// bare '%') stays literal.
std::string percent_decode(const std::string &s);

/// Content type for a file name (extension table shared by the demo
/// servers and the designer); "application/octet-stream" when unknown.
const char *mime_of(const std::string &path);

/// True when the percent-decoded relative path is safe to join onto a
/// root directory: rejects any ".." (also inside longer names), which
/// is stricter than needed but keeps every server's guard identical.
bool safe_rel_path(const std::string &rel);

/// Serve `fs_path` as a static file: read it whole (binary), answer
/// 200 with the matching Content-Type and close the socket. Returns
/// true when served; false means the file is missing and the caller
/// may answer 404 (the socket stays open in that case).
bool try_send_file(int fd, const std::string &fs_path,
                    const char *origin = nullptr);

} // namespace net
} // namespace scheda

#endif // SCHEDA_NET_HTTP_IO_HPP
