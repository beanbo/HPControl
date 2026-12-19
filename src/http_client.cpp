#include "http_client.h"

#include "winzero/base.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>

#include <algorithm>
#include <cstdio>

namespace hpc {

namespace {

struct WinHttpHandle {
    HINTERNET h = nullptr;
    WinHttpHandle() = default;
    explicit WinHttpHandle(HINTERNET handle) : h(handle) {}
    ~WinHttpHandle() {
        if (h) WinHttpCloseHandle(h);
    }
    WinHttpHandle(const WinHttpHandle&) = delete;
    WinHttpHandle& operator=(const WinHttpHandle&) = delete;
    operator HINTERNET() const { return h; }
    explicit operator bool() const { return h != nullptr; }
};

std::string QueryHeaderUtf8(HINTERNET hReq, DWORD headerId) {
    DWORD size = 0;
    WinHttpQueryHeaders(hReq, headerId, WINHTTP_HEADER_NAME_BY_INDEX, nullptr, &size, WINHTTP_NO_HEADER_INDEX);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || size < sizeof(wchar_t)) return {};
    std::wstring buf(size / sizeof(wchar_t), L'\0');
    if (!WinHttpQueryHeaders(hReq, headerId, WINHTTP_HEADER_NAME_BY_INDEX, buf.data(), &size, WINHTTP_NO_HEADER_INDEX)) {
        return {};
    }
    while (!buf.empty() && buf.back() == L'\0') buf.pop_back();
    return wz::WideToUtf8(buf);
}

std::string FormatWinHttpError(DWORD err) {
    char buf[96];
    switch (err) {
        case ERROR_WINHTTP_TIMEOUT: return "Timeout";
        case ERROR_WINHTTP_CANNOT_CONNECT: return "Cannot connect";
        case ERROR_WINHTTP_CONNECTION_ERROR: return "Connection error";
        case ERROR_WINHTTP_NAME_NOT_RESOLVED: return "Host not resolved";
        case ERROR_WINHTTP_SECURE_FAILURE: return "TLS handshake failed";
        default:
            std::snprintf(buf, sizeof(buf), "WinHTTP error %lu", (unsigned long)err);
            return buf;
    }
}

}  // namespace

HttpResponse HttpSend(const HttpRequest& req, std::stop_token stop) {
    HttpResponse res;
    if (stop.stop_requested()) {
        res.error = "Cancelled";
        return res;
    }
    const double t0 = wz::MonotonicSec();

    std::wstring urlW = wz::Utf8ToWide(req.url);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    uc.dwSchemeLength = (DWORD)-1;
    uc.dwHostNameLength = (DWORD)-1;
    uc.dwUrlPathLength = (DWORD)-1;
    uc.dwExtraInfoLength = (DWORD)-1;
    if (!WinHttpCrackUrl(urlW.c_str(), (DWORD)urlW.size(), 0, &uc)) {
        res.error = "Invalid URL";
        return res;
    }

    std::wstring host(uc.lpszHostName, uc.dwHostNameLength);
    std::wstring path;
    if (uc.dwUrlPathLength > 0) path.append(uc.lpszUrlPath, uc.dwUrlPathLength);
    else path = L"/";
    if (uc.dwExtraInfoLength > 0) path.append(uc.lpszExtraInfo, uc.dwExtraInfoLength);

    const bool isHttps = (uc.nScheme == INTERNET_SCHEME_HTTPS);
    const INTERNET_PORT port = uc.nPort ? uc.nPort : (isHttps ? INTERNET_DEFAULT_HTTPS_PORT : INTERNET_DEFAULT_HTTP_PORT);

    // CRITICAL: WINHTTP_ACCESS_TYPE_NO_PROXY ensures local LAN printer traffic bypasses any system/VPN proxy!
    WinHttpHandle hSession(WinHttpOpen(L"HPControl/1.1",
                                       WINHTTP_ACCESS_TYPE_NO_PROXY,
                                       WINHTTP_NO_PROXY_NAME,
                                       WINHTTP_NO_PROXY_BYPASS, 0));
    if (!hSession) {
        res.error = FormatWinHttpError(GetLastError());
        return res;
    }
    WinHttpSetTimeouts(hSession, req.connect_timeout_ms, req.connect_timeout_ms,
                       req.receive_timeout_ms, req.receive_timeout_ms);

    if (stop.stop_requested()) {
        res.error = "Cancelled";
        return res;
    }

    WinHttpHandle hConnect(WinHttpConnect(hSession, host.c_str(), port, 0));
    if (!hConnect) {
        res.error = FormatWinHttpError(GetLastError());
        return res;
    }

    std::wstring methodW = wz::Utf8ToWide(req.method.empty() ? "GET" : req.method);
    DWORD openFlags = isHttps ? WINHTTP_FLAG_SECURE : 0;
    WinHttpHandle hReq(WinHttpOpenRequest(hConnect, methodW.c_str(), path.c_str(),
                                          nullptr, WINHTTP_NO_REFERER,
                                          WINHTTP_DEFAULT_ACCEPT_TYPES, openFlags));
    if (!hReq) {
        res.error = FormatWinHttpError(GetLastError());
        return res;
    }

    const bool authenticated=!req.basic_user.empty() || !req.basic_pass.empty();
    if (authenticated) {
        DWORD policy=WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        if (!isHttps || req.basic_user.empty() ||
            !WinHttpSetOption(hReq,WINHTTP_OPTION_REDIRECT_POLICY,&policy,sizeof(policy))) {
            res.error="Printer credentials require a username and HTTPS without redirects";
            return res;
        }
    } else if (isHttps) {
        DWORD secFlags = SECURITY_FLAG_IGNORE_UNKNOWN_CA |
                         SECURITY_FLAG_IGNORE_CERT_CN_INVALID |
                         SECURITY_FLAG_IGNORE_CERT_DATE_INVALID |
                         SECURITY_FLAG_IGNORE_CERT_WRONG_USAGE;
        WinHttpSetOption(hReq, WINHTTP_OPTION_SECURITY_FLAGS, &secFlags, sizeof(secFlags));
    }

    std::wstring allHeaders;
    if (!req.content_type.empty()) {
        allHeaders += L"Content-Type: " + wz::Utf8ToWide(req.content_type) + L"\r\n";
    }
    if (!req.cookie.empty()) {
        allHeaders += L"Cookie: " + wz::Utf8ToWide(req.cookie) + L"\r\n";
    }
    if (!req.basic_user.empty()) {
        std::string creds = req.basic_user + ":" + req.basic_pass;
        std::string b64 = wz::Base64Encode(reinterpret_cast<const uint8_t*>(creds.data()), creds.size());
        allHeaders += L"Authorization: Basic " + wz::Utf8ToWide(b64) + L"\r\n";
    }
    for (const auto& [k, v] : req.headers) {
        allHeaders += wz::Utf8ToWide(k) + L": " + wz::Utf8ToWide(v) + L"\r\n";
    }

    if (stop.stop_requested()) {
        res.error = "Cancelled";
        return res;
    }

    LPVOID bodyPtr = req.body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(req.body.data());
    DWORD bodyLen = (DWORD)req.body.size();
    BOOL sent = WinHttpSendRequest(hReq,
                                   allHeaders.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : allHeaders.c_str(),
                                   allHeaders.empty() ? 0 : (DWORD)-1L,
                                   bodyPtr, bodyLen, bodyLen, 0);
    if (!sent) {
        res.error = FormatWinHttpError(GetLastError());
        return res;
    }

    if (stop.stop_requested()) {
        res.error = "Cancelled";
        return res;
    }

    if (!WinHttpReceiveResponse(hReq, nullptr)) {
        res.error = FormatWinHttpError(GetLastError());
        return res;
    }

    DWORD status = 0;
    DWORD statusSize = sizeof(status);
    WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX);
    res.status_code = (int)status;
    res.location_header = QueryHeaderUtf8(hReq, WINHTTP_QUERY_LOCATION);
    res.content_type = QueryHeaderUtf8(hReq, WINHTTP_QUERY_CONTENT_TYPE);
    res.set_cookie = QueryHeaderUtf8(hReq, WINHTTP_QUERY_SET_COOKIE);

    DWORD contentLen = 0;
    DWORD clSize = sizeof(contentLen);
    if (!WinHttpQueryHeaders(hReq, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &contentLen, &clSize, WINHTTP_NO_HEADER_INDEX)) {
        contentLen = 0;
    }

    static constexpr size_t kMaxBodyBytes = 64u * 1024u * 1024u;
    if (contentLen > 0 && contentLen < kMaxBodyBytes) {
        res.body.reserve(contentLen);
    }

    char chunk[16384];
    for (;;) {
        if (stop.stop_requested()) {
            res.error = "Cancelled";
            return res;
        }
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(hReq, &avail)) {
            res.error = FormatWinHttpError(GetLastError());
            return res;
        }
        if (avail == 0) break;
        DWORD toRead = (DWORD)std::min<size_t>(avail, sizeof(chunk));
        DWORD read = 0;
        if (!WinHttpReadData(hReq, chunk, toRead, &read)) {
            res.error = FormatWinHttpError(GetLastError());
            return res;
        }
        if (read == 0) break;
        if (res.body.size() + read > kMaxBodyBytes) {
            res.error = "Response too large";
            return res;
        }
        res.body.append(chunk, read);
        if (req.on_progress) {
            req.on_progress(res.body.size(), contentLen);
        }
    }

    res.elapsed_ms = (wz::MonotonicSec() - t0) * 1000.0;
    res.ok = true;
    return res;
}

std::string ResolveUrl(const std::string& baseUrl, const std::string& location) {
    if (location.empty()) return {};
    if (location.starts_with("http://") || location.starts_with("https://")) {
        return location;
    }
    std::wstring baseW = wz::Utf8ToWide(baseUrl);
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    uc.dwSchemeLength = (DWORD)-1;
    uc.dwHostNameLength = (DWORD)-1;
    if (!WinHttpCrackUrl(baseW.c_str(), (DWORD)baseW.size(), 0, &uc)) {
        return location;
    }
    std::string origin = wz::WideToUtf8(std::wstring(uc.lpszScheme, uc.dwSchemeLength)) + "://" +
                         wz::WideToUtf8(std::wstring(uc.lpszHostName, uc.dwHostNameLength));
    if (uc.nPort) {
        bool defaultPort = (uc.nScheme == INTERNET_SCHEME_HTTP && uc.nPort == 80) ||
                           (uc.nScheme == INTERNET_SCHEME_HTTPS && uc.nPort == 443);
        if (!defaultPort) origin += ":" + std::to_string(uc.nPort);
    }
    if (location.front() == '/') return origin + location;
    std::string b = baseUrl;
    if (!b.empty() && b.back() != '/') b.push_back('/');
    return b + location;
}

}  // namespace hpc
