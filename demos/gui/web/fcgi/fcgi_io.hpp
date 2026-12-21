//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        fcgi_io.hpp
/// \brief       Minimal FastCGI record layer for the web FCGI adapter.
///
///              Implements the record-framing subset a FastCGI RESPONDER
///              needs: BEGIN_REQUEST / PARAMS / STDIN / ABORT_REQUEST
///              records in, STDOUT / STDERR / END_REQUEST records out.
///              Self-contained (no libfcgi dependency): the wire format
///              is an 8-byte header plus a 16-bit-length payload.
///              Management records (request id 0, e.g. GET_VALUES) are
///              ignored, which nginx and apache accept. One connection
///              may carry several sequential requests (the web servers'
///              actual behaviour); interleaved multiplexing is not
///              supported.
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
#ifndef SCHEDA_WEB_FCGI_IO_HPP
#define SCHEDA_WEB_FCGI_IO_HPP

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>

namespace scheda_gui 
{
namespace web 
{
namespace fcgi 
{

/// FCGI record types (FastCGI 1.0 spec, www.fastcgi.com/devkit).
enum : std::uint8_t
{
    kBeginRequest = 1,      ///< role + flags, first record of a request
    kAbortRequest = 2,      ///< drop a pending request
    kEndRequest = 3,        ///< appStatus + protocol status (reply)
    kParams = 4,            ///< name/value environment (empty record = end)
    kStdin = 5,             ///< request body (empty record = end)
    kStdout = 6,            ///< response stream
    kStderr = 7,            ///< diagnostic stream (not used here)
    kData = 8,              ///< FILTER data, ignored
    kGetValues = 9,         ///< management query, ignored
    kGetValuesResult = 10,  ///< (never sent)
    kUnknownType = 11,
};

/// BEGIN_REQUEST roles.
enum : std::uint16_t
{
    kRoleResponder = 1,     ///< the only role this layer implements
};

/// END_REQUEST protocol status values.
enum : std::uint8_t
{
    kRequestComplete = 0,   ///< request handled
    kUnknownRole = 3,       ///< BEGIN_REQUEST asked for another role
};

/// BEGIN_REQUEST flags.
enum : std::uint8_t
{
    kFlagKeepConn = 1,      ///< client wants the connection kept open
};

/// Upper bound of one record payload (16-bit contentLength).
constexpr std::size_t kMaxRecordContent = 65535;

/// One FCGI record (padding already stripped).
struct record
{
    std::uint8_t type = 0;
    std::uint16_t request_id = 0;
    std::string content;
};

/// Read one record (8-byte header + payload + padding). Returns false on
/// EOF, receive timeout or malformed framing (version != 1).
bool read_record(int fd, record &rec);

/// Write one record. The caller must chunk `content` down to
/// kMaxRecordContent. Returns false when the socket write fails.
bool write_record(int fd, std::uint8_t type, std::uint16_t request_id,
                  const std::string &content);

/// Decode a FCGI_PARAMS payload (1/4-byte length-prefixed pairs) into a
/// map. A malformed tail is dropped.
std::map<std::string, std::string> parse_params(const std::string &content);

} // namespace fcgi
} // namespace web
} // namespace scheda_gui

#endif // SCHEDA_WEB_FCGI_IO_HPP
