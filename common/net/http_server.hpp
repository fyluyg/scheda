//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        http_server.hpp
/// \brief       Listen-socket setup and accept loop shared by the demo
///              servers.
///
///              Complements net/http_io.hpp: bind_server() opens the
///              listening socket, serve_loop() polls it and hands every
///              accepted connection to a handler callback. Used by both
///              the designer server and the viewer preview server.
///              Socket primitives (close_fd, sock_*) live in
///              net/net_sock.hpp.
///
/// \version     v0.2.0
/// \author      fylu
/// \date        2026-12-15
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-15 | 0.1.0 | fylu | Promoted from designer/server.cpp (designer + viewer share it)
/// 2026-12-18 | 0.2.0 | fylu | close_fd moved to net/net_sock.hpp (shared
///                            socket shims, no per-file Winsock branches)
//********************************************************************
#ifndef SCHEDA_NET_HTTP_SERVER_HPP
#define SCHEDA_NET_HTTP_SERVER_HPP

#include <atomic>
#include <cstdint>
#include <functional>

namespace scheda {
namespace net {

/// socket(AF_INET, SOCK_STREAM) + SO_REUSEADDR + bind + listen(8).
/// `host` is an IPv4 dotted address; null or empty means loopback.
/// Returns the fd or -1 (an error message went to stderr).
int bind_server(const char *host, std::uint16_t port);

/// Actual bound port of the listening socket. A port of 0 asks the kernel
/// for an ephemeral port, so callers must query (and print) the real one;
/// returns 0 when the query fails.
std::uint16_t bound_port(int fd);

/// Accept loop for a single-threaded server. Polls `listen_fd` with a
/// 500 ms timeout so `stop` (optional, may be null) ends the loop without
/// a new connection; sets a 10 s receive timeout on every accepted socket
/// so half-open clients cannot stall it, then calls `handle(fd)`, which
/// owns closing the connection. Returns when `stop` becomes true or
/// polling fails.
void serve_loop(int listen_fd, const std::atomic_bool *stop,
                const std::function<void(int)> &handle);

} // namespace net
} // namespace scheda

#endif // SCHEDA_NET_HTTP_SERVER_HPP
