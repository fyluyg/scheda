//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        net_sock.hpp
/// \brief       Socket primitives absorbing the Winsock/POSIX surface
///              differences, shared by the demo servers and the tools.
///
///              The fd stays an int everywhere (Windows socket handles
///              fit, so the SOCKET type never leaks into shared code),
///              send/recv keep an int-return contract and the close/
///              poll/timeout calls are single-path. include
///              plat/plat_util.hpp for the winsock2-before-windows.h
///              ordering when a translation unit also needs the Win32
///              API.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-18
//********************************************************************
#ifndef SCHEDA_NET_SOCK_HPP
#define SCHEDA_NET_SOCK_HPP

#include <cstdint>
#include <cstdio>
#include <string>

#ifdef _WIN32
// winsock2.h before windows.h, or the latter pulls in winsock.h.
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

namespace scheda {
namespace net {

/// WSAStartup must run before the first socket call and must not be
/// re-entered; a function-local static does both jobs (no-op on POSIX).
inline bool ensure_winsock()
{
#ifdef _WIN32
    static const bool ok = []() {
        WSADATA data;
        return ::WSAStartup(MAKEWORD(2, 2), &data) == 0;
    }();
    if (!ok)
        std::fprintf(stderr, "WSAStartup failed\n");
    return ok;
#else
    return true;
#endif
}

/// True when the last socket call was interrupted (WSAEINTR / EINTR).
inline bool sock_interrupted()
{
#ifdef _WIN32
    return ::WSAGetLastError() == WSAEINTR;
#else
    return errno == EINTR;
#endif
}

/// Close a socket (closesocket on Winsock, close on POSIX); kept under
/// its historical name for the existing call sites.
inline void close_fd(int fd)
{
    if (fd < 0)
        return;
#ifdef _WIN32
    ::closesocket(static_cast<SOCKET>(fd));
#else
    ::close(fd);
#endif
}

/// send() with an int-return contract (payloads here are small);
/// MSG_NOSIGNAL on POSIX so a vanished client fails the call instead
/// of raising SIGPIPE and killing the server.
inline int sock_send(int fd, const void *p, std::size_t n)
{
#ifdef _WIN32
    return ::send(static_cast<SOCKET>(fd), static_cast<const char *>(p),
                  static_cast<int>(n), 0);
#else
    return static_cast<int>(::send(fd, p, n, MSG_NOSIGNAL));
#endif
}

/// recv() with an int-return contract.
inline int sock_recv(int fd, void *p, std::size_t n)
{
#ifdef _WIN32
    return ::recv(static_cast<SOCKET>(fd), static_cast<char *>(p),
                  static_cast<int>(n), 0);
#else
    return static_cast<int>(::recv(fd, p, n, 0));
#endif
}

/// Blocking receive timeout (milliseconds); a wedged peer then fails
/// recv instead of stalling the caller forever.
inline void sock_set_recv_timeout(int fd, int ms)
{
#ifdef _WIN32
    // Winsock SO_RCVTIMEO takes a DWORD of milliseconds.
    const DWORD t = static_cast<DWORD>(ms);
    ::setsockopt(static_cast<SOCKET>(fd), SOL_SOCKET, SO_RCVTIMEO,
                 reinterpret_cast<const char *>(&t), sizeof t);
#else
    timeval tv{};
    tv.tv_sec = ms / 1000;
    tv.tv_usec = (ms % 1000) * 1000;
    ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
#endif
}

/// Wait until the socket is readable or `ms` elapses (WSAPoll/poll).
/// > 0 readable, 0 timeout, -1 error.
inline int sock_wait_readable(int fd, int ms)
{
#ifdef _WIN32
    WSAPOLLFD pfd{static_cast<SOCKET>(fd), POLLIN, 0};
    return ::WSAPoll(&pfd, 1, ms);
#else
    pollfd pfd{fd, POLLIN, 0};
    return ::poll(&pfd, 1, ms);
#endif
}

/// TCP connect to host:port; -1 on failure.
inline int sock_connect(const std::string &host, int port)
{
#ifdef _WIN32
    if (!ensure_winsock())
        return -1;
    const SOCKET s = ::socket(AF_INET, SOCK_STREAM, 0);
    if (s == INVALID_SOCKET)
        return -1;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<u_short>(port));
    ::inet_pton(AF_INET, host.c_str(), &addr.sin_addr);
    if (::connect(s, reinterpret_cast<sockaddr *>(&addr), sizeof addr) !=
        0)
    {
        ::closesocket(s);
        return -1;
    }
    return static_cast<int>(s);
#else
    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
        return -1;
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(static_cast<std::uint16_t>(port));
    ::inet_pton(AF_INET, host.c_str(), &addr.sin_addr);
    if (::connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof addr) !=
        0)
    {
        ::close(fd);
        return -1;
    }
    return fd;
#endif
}

/// Actual bound port of a listener (getsockname); 0 when the query
/// fails.
inline std::uint16_t sock_bound_port(int fd)
{
    sockaddr_in addr{};
#ifdef _WIN32
    int len = sizeof addr;
#else
    socklen_t len = sizeof addr;
#endif
    if (fd < 0 ||
        ::getsockname(fd, reinterpret_cast<sockaddr *>(&addr), &len) != 0)
        return 0;
    return ntohs(addr.sin_port);
}

} // namespace net
} // namespace scheda

#endif // SCHEDA_NET_SOCK_HPP
