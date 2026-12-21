//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        http_server.cpp
/// \brief       Listen-socket setup and accept loop shared by the demo
///              servers.
///
///              bind_server() opens the listening socket; serve_loop()
///              polls it (500 ms wakeups, so a stop flag can end the
///              loop without a new connection), times out half-open
///              connections and hands every accepted fd to the handler.
///
///              POSIX sockets on Linux; Winsock2 on Windows (the fd stays
///              an int - Windows socket handles fit, and the SOCKET type
///              cannot leak into the shared demo code).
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
/// 2026-12-16 | 0.2.0 | fylu | Winsock2 port (Windows demo verification):
///                            WSAStartup guard, WSAPoll, closesocket, DWORD
///                            receive timeout; close_fd() shared wrapper
/// 2026-12-17 | 0.3.0 | fylu | bound_port(): query the kernel-assigned port
///                            (port 0 = ephemeral) so callers print the
///                            real URL instead of ":0"
/// 2026-12-18 | 0.4.0 | fylu | Winsock branches folded into net/net_sock.hpp
///                            (sock_* shims): this file keeps a single code path
//********************************************************************
#include "net/http_server.hpp"

#include "net/net_sock.hpp"

#include <cstdio>
#include <cstring>

namespace scheda {
namespace net {

int bind_server(const char *host, std::uint16_t port)
{
    if (!ensure_winsock())
        return -1;
    int fd = static_cast<int>(::socket(AF_INET, SOCK_STREAM, 0));
    if (fd < 0)
    {
        std::perror("socket");
        return -1;
    }
    int reuse = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char *>(&reuse), sizeof(reuse));

    sockaddr_in addr;
    std::memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    if (host == nullptr || *host == '\0')
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    else if (::inet_pton(AF_INET, host, &addr.sin_addr) != 1)
    {
        std::fprintf(stderr, "invalid bind address: %s\n", host);
        close_fd(fd);
        return -1;
    }
    addr.sin_port = htons(port);
    if (::bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) < 0)
    {
        std::perror("bind");
        close_fd(fd);
        return -1;
    }
    if (::listen(fd, 8) < 0)
    {
        std::perror("listen");
        close_fd(fd);
        return -1;
    }
    return fd;
}

std::uint16_t bound_port(int fd)
{
    return sock_bound_port(fd);
}

void serve_loop(int listen_fd, const std::atomic_bool *stop,
                const std::function<void(int)> &handle)
{
    for (;;)
    {
        if (stop != nullptr && stop->load())
            break;

        // Poll so the stop flag wakes the loop without a new connection.
        const int pr = sock_wait_readable(listen_fd, 500);
        if (pr < 0)
        {
            if (sock_interrupted())
                continue;
            std::perror("poll");
            break;
        }
        if (pr == 0)
            continue;

        const int c = static_cast<int>(::accept(listen_fd, nullptr, nullptr));
        if (c < 0)
        {
            if (sock_interrupted())
                continue;
            std::perror("accept");
            continue;
        }

        // A half-open connection (client connected but never sends) would
        // otherwise block this single-threaded loop in recv() forever and
        // stall every other client: fail reads after 10 s.
        sock_set_recv_timeout(c, 10000);

        handle(c);
    }
}

} // namespace net
} // namespace scheda
