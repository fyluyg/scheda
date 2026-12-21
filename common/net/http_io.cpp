//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        http_io.cpp
/// \brief       Minimal HTTP/1.1 socket I/O shared by the demo servers.
///
///              One request per connection, keep-alive not supported
///              (Connection: close); the accept loop in http_server.cpp
///              feeds the parsed requests to the handlers.
///
/// \version     v0.4.0
/// \author      fylu
/// \date        2026-12-15
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-15 | 0.1.0 | fylu | Promoted from designer/http_io.cpp (designer + viewer share it)
/// 2026-12-16 | 0.2.0 | fylu | Winsock2 port (Windows demo verification)
/// 2026-12-18 | 0.3.0 | fylu | recv/send Winsock branches folded into
///                           net/net_sock.hpp (sock_recv/sock_send)
/// 2026-12-18 | 0.4.0 | fylu | try_send_file (static file responder shared
///                           by the demo servers' asset/download routes)
//********************************************************************
#include "net/http_io.hpp"

#include "net/net_sock.hpp"
#include "plat/plat_util.hpp"

#include <cstdlib>
#include <string>

namespace scheda
{
namespace net
{

namespace
{

/// True when `origin` names a loopback browser page
/// ("http://127.0.0.1", "http://localhost" or "http://[::1]", any port).
/// Only these origins may use the API cross-origin.
bool origin_is_local(const char *origin)
{
    if (origin == nullptr || *origin == '\0')
    {
        return false;
    }
    const std::string o = origin;
    if (o.compare(0, 7, "http://") != 0)
    {
        return false;
    }
    std::string host;
    if (o[7] == '[')
    {
        // Bracket IPv6 form "http://[::1]:8080".
        const std::size_t close = o.find(']', 8);
        host = o.substr(7, close == std::string::npos
                               ? std::string::npos
                               : close - 7 + 1);
    }
    else
    {
        const std::size_t port = o.find(':', 7);
        host = o.substr(7, port == std::string::npos ? std::string::npos
                                                     : port - 7);
    }
    return host == "127.0.0.1" || host == "localhost" || host == "[::1]";
}

} // namespace

const std::size_t kMaxRequest = 8u * 1024u * 1024u;

std::string trim(const std::string &s)
{
    std::size_t b = 0;
    while (b < s.size() && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r'))
    {
        ++b;
    }
    std::size_t e = s.size();
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r'))
    {
        --e;
    }
    return s.substr(b, e - b);
}

bool read_request(int fd, http_request &req)
{
    std::string raw;
    while (raw.find("\r\n\r\n") == std::string::npos)
    {
        char tmp[4096];
        const int n = sock_recv(fd, tmp, sizeof(tmp));
        if (n <= 0)
        {
            return false;
        }
        raw.append(tmp, static_cast<std::size_t>(n));
        if (raw.size() > kMaxRequest)
        {
            return false;
        }
    }

    const std::size_t header_end = raw.find("\r\n\r\n");
    const std::string head = raw.substr(0, header_end);
    std::string body = raw.substr(header_end + 4);

    const std::size_t first_nl = head.find("\r\n");
    const std::string request_line = head.substr(0, first_nl);
    std::size_t sp1 = request_line.find(' ');
    std::size_t sp2 = request_line.rfind(' ');
    if (sp1 == std::string::npos || sp2 == std::string::npos || sp2 <= sp1)
    {
        return false;
    }
    req.method = request_line.substr(0, sp1);
    req.path = request_line.substr(sp1 + 1, sp2 - sp1 - 1);

    std::size_t pos = first_nl == std::string::npos ? 0 : first_nl + 2;
    while (pos < head.size())
    {
        const std::size_t nl = head.find("\r\n", pos);
        const std::string line =
            head.substr(pos, nl == std::string::npos ? std::string::npos
                                                     : nl - pos);
        const std::size_t colon = line.find(':');
        if (colon != std::string::npos)
        {
            std::string name = line.substr(0, colon);
            for (char &c : name)
            {
                if (c >= 'A' && c <= 'Z')
                {
                    c = static_cast<char>(c - 'A' + 'a');
                }
            }
            req.headers[name] = trim(line.substr(colon + 1));
        }
        if (nl == std::string::npos)
        {
            break;
        }
        pos = nl + 2;
    }

    std::size_t content_length = 0;
    const auto cl = req.headers.find("content-length");
    if (cl != req.headers.end())
        content_length = static_cast<std::size_t>(
            std::strtoul(cl->second.c_str(), nullptr, 10));

    while (body.size() < content_length)
    {
        char tmp[4096];
        const int n = sock_recv(fd, tmp, sizeof(tmp));
        if (n <= 0)
            return false;
        body.append(tmp, static_cast<std::size_t>(n));
        if (body.size() > kMaxRequest)
        {
            return false;
        }
    }
    req.body = body.substr(0, content_length);
    return true;
}

void send_all(int fd, const std::string &data)
{
    std::size_t sent = 0;
    while (sent < data.size())
    {
        // sock_send: no SIGPIPE on Windows, MSG_NOSIGNAL on POSIX - a
        // vanished client (browser refresh/close) fails the send with
        // EPIPE instead of killing the whole server process.
        const int n = sock_send(fd, data.data() + sent, data.size() - sent);
        if (n <= 0)
        {
            return;
        }
        sent += static_cast<std::size_t>(n);
    }
}

void send_response(int fd, int status, const char *reason,
                    const char *content_type, const std::string &body,
                    const char *origin)
{
    std::string head = "HTTP/1.1 ";
    head += std::to_string(status);
    head += ' ';
    head += reason;
    head += "\r\nContent-Type: ";
    head += content_type;
    head += "\r\nContent-Length: ";
    head += std::to_string(body.size());
    head += "\r\nConnection: close";
    // HTML shells must never come from cache: they are not version-stamped
    // (only their asset URLs are), and a stale shell would keep pulling old
    // CSS/JS ?v= strings. Harmless for API/JSON responses too.
    head += "\r\nCache-Control: no-cache";
    // Reflect the Origin only for loopback pages; a hostile cross-origin
    // page gets no CORS header and its browser refuses to read the body.
    if (origin_is_local(origin))
    {
        head += "\r\nAccess-Control-Allow-Origin: ";
        head += origin;
    }
    head += "\r\n\r\n";
    send_all(fd, head);
    if (!body.empty())
    {
        send_all(fd, body);
    }
}

std::string percent_decode(const std::string &s)
{
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i)
    {
        if (s[i] == '%' && i + 2 < s.size())
        {
            const auto hex = [](char c) -> int
            {
                if (c >= '0' && c <= '9')
                    return c - '0';
                if (c >= 'a' && c <= 'f')
                    return c - 'a' + 10;
                if (c >= 'A' && c <= 'F')
                    return c - 'A' + 10;
                return -1;
            };
            const int hi = hex(s[i + 1]);
            const int lo = hex(s[i + 2]);
            if (hi >= 0 && lo >= 0)
            {
                out += static_cast<char>((hi << 4) | lo);
                i += 2;
                continue;
            }
        }
        out += s[i];
    }
    return out;
}

const char *mime_of(const std::string &path)
{
    const std::size_t dot = path.find_last_of('.');
    if (dot == std::string::npos)
        return "application/octet-stream";
    const std::string ext = path.substr(dot + 1);
    if (ext == "html" || ext == "htm")
        return "text/html; charset=utf-8";
    if (ext == "js" || ext == "mjs")
        return "application/javascript; charset=utf-8";
    if (ext == "css")
        return "text/css; charset=utf-8";
    if (ext == "json")
        return "application/json; charset=utf-8";
    if (ext == "svg")
        return "image/svg+xml";
    if (ext == "png")
        return "image/png";
    if (ext == "jpg" || ext == "jpeg")
        return "image/jpeg";
    if (ext == "gif")
        return "image/gif";
    if (ext == "pdf")
        return "application/pdf";
    if (ext == "glb")
        return "model/gltf-binary";
    return "application/octet-stream";
}

bool safe_rel_path(const std::string &rel)
{
    // Identical guard in every server: ".." anywhere is refused, which
    // also covers %2e%2e after decoding and names like "a..b".
    return rel.find("..") == std::string::npos;
}

bool try_send_file(int fd, const std::string &fs_path, const char *origin)
{
    std::string content;
    if (!plat::read_file(fs_path, content))
        return false;
    send_response(fd, 200, "OK", mime_of(fs_path), content, origin);
    close_fd(fd);
    return true;
}

} // namespace net
} // namespace scheda
