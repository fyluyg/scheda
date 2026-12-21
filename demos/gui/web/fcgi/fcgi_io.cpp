//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        fcgi_io.cpp
/// \brief       FastCGI record framing (see fcgi_io.hpp).
///
///              Socket I/O is plain ::recv/::send on the blocking fd —
///              the adapter runs under scheda::net::serve_loop, which
///              sets a 10 s receive timeout, so a stalled peer surfaces
///              as a failed read instead of hanging the server. Sends
///              use MSG_NOSIGNAL: a vanished client fails the write
///              instead of raising SIGPIPE and killing the process.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-16
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-16 | 0.1.0 | fylu | Initial version
//********************************************************************
#include "fcgi_io.hpp"

#include <sys/socket.h>
#include <sys/types.h>

namespace scheda_gui 
{
namespace web 
{
namespace fcgi 
{

bool read_record(int fd, record &rec)
{
    // 8-byte header: version, type, requestIdB1, requestIdB0,
    // contentLengthB1, contentLengthB0, paddingLength, reserved.
    unsigned char hdr[8];
    std::size_t got = 0;
    while (got < sizeof(hdr))
    {
        const ssize_t n = ::recv(fd, hdr + got, sizeof(hdr) - got, 0);
        if (n <= 0)
            return false;
        got += static_cast<std::size_t>(n);
    }
    if (hdr[0] != 1)
        return false; // unknown protocol version

    rec.type = hdr[1];
    rec.request_id = static_cast<std::uint16_t>((hdr[2] << 8) | hdr[3]);
    const std::size_t len = (hdr[4] << 8) | hdr[5];
    const std::size_t pad = hdr[6];

    std::string buf(len + pad, '\0');
    got = 0;
    while (got < buf.size())
    {
        const ssize_t n = ::recv(fd, &buf[got], buf.size() - got, 0);
        if (n <= 0)
            return false;
        got += static_cast<std::size_t>(n);
    }
    rec.content.assign(buf, 0, len);
    return true;
}

bool write_record(int fd, std::uint8_t type, std::uint16_t request_id,
                    const std::string &content)
{
    if (content.size() > kMaxRecordContent)
        return false;
    std::string out;
    out.reserve(8 + content.size());
    out += static_cast<char>(1); // version
    out += static_cast<char>(type);
    out += static_cast<char>((request_id >> 8) & 0xFF);
    out += static_cast<char>(request_id & 0xFF);
    out += static_cast<char>((content.size() >> 8) & 0xFF);
    out += static_cast<char>(content.size() & 0xFF);
    out += '\0'; // padding
    out += '\0'; // reserved
    out += content;

    std::size_t off = 0;
    while (off < out.size())
    {
        const ssize_t n =
            ::send(fd, out.data() + off, out.size() - off, MSG_NOSIGNAL);
        if (n <= 0)
            return false;
        off += static_cast<std::size_t>(n);
    }
    return true;
}

std::map<std::string, std::string> parse_params(const std::string &content)
{
    std::map<std::string, std::string> out;
    std::size_t off = 0;
    // Name/value lengths: one byte below 128, four bytes above (the high
    // bit of the first byte is set in the 4-byte form).
    const auto read_len = [&](std::size_t &len)
    {
        if (off >= content.size())
            return false;
        const unsigned char c = static_cast<unsigned char>(content[off]);
        if ((c & 0x80) == 0)
        {
            len = c;
            ++off;
            return true;
        }
        if (off + 4 > content.size())
            return false;
        len = (static_cast<std::size_t>(c & 0x7F) << 24) |
                (static_cast<std::size_t>(
                    static_cast<unsigned char>(content[off + 1]))
                << 16) |
                (static_cast<std::size_t>(
                    static_cast<unsigned char>(content[off + 2]))
                << 8) |
                static_cast<std::size_t>(
                    static_cast<unsigned char>(content[off + 3]));
        off += 4;
        return true;
    };
    while (off < content.size())
    {
        std::size_t name_len = 0;
        std::size_t value_len = 0;
        if (!read_len(name_len) || !read_len(value_len) ||
            off + name_len + value_len > content.size())
            break; // malformed tail: drop the rest
        out[content.substr(off, name_len)] =
            content.substr(off + name_len, value_len);
        off += name_len + value_len;
    }
    return out;
}

} // namespace fcgi
} // namespace web
} // namespace scheda_gui
