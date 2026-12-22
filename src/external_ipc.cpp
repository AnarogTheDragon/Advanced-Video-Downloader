#define UNICODE
#define _UNICODE
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <winsock2.h>
#include <ws2tcpip.h>
#include "external_ipc.h"
#include "queue_manager.h"
#include "utils.h"
#include "../res/resource.h"
#include <cwctype>
#include <cctype>
#include <sstream>
#include <algorithm>
#include <ctime>

namespace {

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return "";
    int len = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.length(), NULL, 0, NULL, NULL);
    if (len <= 0) return "";
    std::string out(len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.length(), &out[0], len, NULL, NULL);
    return out;
}

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.length(), NULL, 0);
    if (len <= 0) return L"";
    std::wstring out(len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.length(), &out[0], len);
    return out;
}

int HexVal(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

std::string JsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
            case '\"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    sprintf_s(buf, "\\u%04x", (unsigned int)c);
                    out += buf;
                } else {
                    out += (char)c;
                }
                break;
        }
    }
    return out;
}

// Minimal recursive JSON value parser for external HTTP / IPC payloads
struct JsonVal {
    enum Type { Null, Bool, Number, String, Array, Object } type = Null;
    bool boolVal = false;
    double numVal = 0.0;
    std::string strVal;
    std::vector<JsonVal> arrVal;
    std::vector<std::pair<std::string, JsonVal>> objVal;

    const JsonVal* Find(const char* key) const {
        if (type != Object) return nullptr;
        for (const auto& kv : objVal) {
            if (_stricmp(kv.first.c_str(), key) == 0) return &kv.second;
        }
        return nullptr;
    }
};

class JsonParser {
public:
    explicit JsonParser(const std::string& src) : m_src(src), m_pos(0) {}

    bool Parse(JsonVal& out) {
        SkipWs();
        if (!ParseValue(out, 0)) return false;
        SkipWs();
        return m_pos == m_src.size();
    }

private:
    void SkipWs() {
        while (m_pos < m_src.size() && (unsigned char)m_src[m_pos] <= 32) m_pos++;
    }

    bool ParseValue(JsonVal& out, int depth) {
        if (depth > 32) return false;
        SkipWs();
        if (m_pos >= m_src.size()) return false;
        char c = m_src[m_pos];
        if (c == '{') return ParseObject(out, depth + 1);
        if (c == '[') return ParseArray(out, depth + 1);
        if (c == '\"') {
            out.type = JsonVal::String;
            return ParseString(out.strVal);
        }
        if (c == 't' && m_src.compare(m_pos, 4, "true") == 0) {
            m_pos += 4;
            out.type = JsonVal::Bool;
            out.boolVal = true;
            return true;
        }
        if (c == 'f' && m_src.compare(m_pos, 5, "false") == 0) {
            m_pos += 5;
            out.type = JsonVal::Bool;
            out.boolVal = false;
            return true;
        }
        if (c == 'n' && m_src.compare(m_pos, 4, "null") == 0) {
            m_pos += 4;
            out.type = JsonVal::Null;
            return true;
        }
        if (c == '-' || isdigit((unsigned char)c)) {
            size_t start = m_pos;
            if (m_src[m_pos] == '-') m_pos++;
            while (m_pos < m_src.size() && (isdigit((unsigned char)m_src[m_pos]) || m_src[m_pos] == '.' ||
                   m_src[m_pos] == 'e' || m_src[m_pos] == 'E' || m_src[m_pos] == '+' || m_src[m_pos] == '-')) {
                m_pos++;
            }
            try {
                out.numVal = std::stod(m_src.substr(start, m_pos - start));
                out.type = JsonVal::Number;
                return true;
            } catch (...) {
                return false;
            }
        }
        return false;
    }

    static void AppendUtf8Codepoint(std::string& out, uint32_t cp) {
        if (cp <= 0x7F) {
            out += (char)cp;
        } else if (cp <= 0x7FF) {
            out += (char)(0xC0 | ((cp >> 6) & 0x1F));
            out += (char)(0x80 | (cp & 0x3F));
        } else if (cp <= 0xFFFF) {
            out += (char)(0xE0 | ((cp >> 12) & 0x0F));
            out += (char)(0x80 | ((cp >> 6) & 0x3F));
            out += (char)(0x80 | (cp & 0x3F));
        } else if (cp <= 0x10FFFF) {
            out += (char)(0xF0 | ((cp >> 18) & 0x07));
            out += (char)(0x80 | ((cp >> 12) & 0x3F));
            out += (char)(0x80 | ((cp >> 6) & 0x3F));
            out += (char)(0x80 | (cp & 0x3F));
        }
    }

    bool ParseHex4(uint32_t& val) {
        if (m_pos + 4 > m_src.size()) return false;
        val = 0;
        for (int i = 0; i < 4; ++i) {
            int d = HexVal(m_src[m_pos++]);
            if (d < 0) return false;
            val = (val << 4) | (uint32_t)d;
        }
        return true;
    }

    bool ParseString(std::string& out) {
        if (m_pos >= m_src.size() || m_src[m_pos] != '\"') return false;
        m_pos++;
        out.clear();
        while (m_pos < m_src.size()) {
            char c = m_src[m_pos++];
            if (c == '\"') return true;
            if (c == '\\') {
                if (m_pos >= m_src.size()) return false;
                char esc = m_src[m_pos++];
                switch (esc) {
                    case '\"': out += '\"'; break;
                    case '\\': out += '\\'; break;
                    case '/':  out += '/'; break;
                    case 'b':  out += '\b'; break;
                    case 'f':  out += '\f'; break;
                    case 'n':  out += '\n'; break;
                    case 'r':  out += '\r'; break;
                    case 't':  out += '\t'; break;
                    case 'u': {
                        uint32_t cp = 0;
                        if (!ParseHex4(cp)) return false;
                        if (cp >= 0xD800 && cp <= 0xDBFF && m_pos + 6 <= m_src.size() &&
                            m_src[m_pos] == '\\' && m_src[m_pos + 1] == 'u') {
                            m_pos += 2;
                            uint32_t low = 0;
                            if (!ParseHex4(low)) return false;
                            if (low >= 0xDC00 && low <= 0xDFFF) {
                                cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
                            }
                        }
                        AppendUtf8Codepoint(out, cp);
                        break;
                    }
                    default: out += esc; break;
                }
            } else {
                out += c;
            }
        }
        return false;
    }

    bool ParseArray(JsonVal& out, int depth) {
        m_pos++; // '['
        out.type = JsonVal::Array;
        SkipWs();
        if (m_pos < m_src.size() && m_src[m_pos] == ']') {
            m_pos++;
            return true;
        }
        while (m_pos < m_src.size()) {
            JsonVal elem;
            if (!ParseValue(elem, depth)) return false;
            out.arrVal.push_back(std::move(elem));
            SkipWs();
            if (m_pos >= m_src.size()) return false;
            if (m_src[m_pos] == ']') {
                m_pos++;
                return true;
            }
            if (m_src[m_pos] != ',') return false;
            m_pos++;
        }
        return false;
    }

    bool ParseObject(JsonVal& out, int depth) {
        m_pos++; // '{'
        out.type = JsonVal::Object;
        SkipWs();
        if (m_pos < m_src.size() && m_src[m_pos] == '}') {
            m_pos++;
            return true;
        }
        while (m_pos < m_src.size()) {
            SkipWs();
            std::string key;
            if (!ParseString(key)) return false;
            SkipWs();
            if (m_pos >= m_src.size() || m_src[m_pos] != ':') return false;
            m_pos++;
            JsonVal val;
            if (!ParseValue(val, depth)) return false;
            out.objVal.emplace_back(std::move(key), std::move(val));
            SkipWs();
            if (m_pos >= m_src.size()) return false;
            if (m_src[m_pos] == '}') {
                m_pos++;
                return true;
            }
            if (m_src[m_pos] != ',') return false;
            m_pos++;
        }
        return false;
    }

    const std::string& m_src;
    size_t m_pos = 0;
};

void ParseQueryStringIntoRequest(const std::wstring& query, ExternalDownloadRequest& outReq) {
    size_t pos = 0;
    while (pos < query.length()) {
        size_t amp = query.find(L'&', pos);
        if (amp == std::wstring::npos) amp = query.length();
        std::wstring pair = query.substr(pos, amp - pos);
        pos = amp + 1;
        if (pair.empty()) continue;

        size_t eq = pair.find(L'=');
        std::wstring rawKey = (eq == std::wstring::npos) ? pair : pair.substr(0, eq);
        std::wstring rawVal = (eq == std::wstring::npos) ? L"" : pair.substr(eq + 1);

        std::wstring key = ExternalIPC::PercentDecodeUtf8(rawKey, true);
        for (wchar_t& c : key) c = towlower(c);
        std::wstring val = ExternalIPC::PercentDecodeUtf8(rawVal, true);

        if (key == L"url" || key == L"u" || key == L"link") {
            outReq.url = Utils::ValidateAndSanitizeUrl(val);
        } else if (key == L"title" || key == L"name" || key == L"filename") {
            outReq.title = Utils::Trim(val);
        } else if (key == L"referer" || key == L"ref" || key == L"origin") {
            std::wstring cleanRef = Utils::ValidateAndSanitizeUrl(val);
            if (!cleanRef.empty()) outReq.referer = cleanRef;
        } else if (key == L"format" || key == L"fmt") {
            int fc = ExternalIPC::ParseFormatCode(val);
            if (fc >= 0) outReq.formatCode = fc;
        }
    }
}

bool IsSafeCookieToken(const std::string& s, size_t maxLen, bool allowEmpty) {
    if (s.empty()) return allowEmpty;
    if (s.size() > maxLen) return false;
    for (unsigned char c : s) {
        if (c == '\r' || c == '\n' || c == '\t' || c == '\0' || c < 0x20 || c == 0x7F) {
            return false;
        }
    }
    return true;
}

bool IsValidCookieDomain(const std::string& domain) {
    if (!IsSafeCookieToken(domain, 255, false)) return false;
    if (domain.find('.') == std::string::npos) return false;
    for (unsigned char c : domain) {
        if (c == ' ' || c == '/' || c == '\\' || c == ':' || c == '?' || c == '#' || c == ';' || c == ',') {
            return false;
        }
    }
    return true;
}

bool IsValidCookiePath(const std::string& path) {
    if (!IsSafeCookieToken(path, 512, false)) return false;
    return path[0] == '/';
}

std::string NormalizeJsonCookiesArray(const JsonVal& arrVal, int* outValidCount, int* outExpiredCount, int64_t nowEpoch) {
    if (outValidCount) *outValidCount = 0;
    if (outExpiredCount) *outExpiredCount = 0;
    if (arrVal.type != JsonVal::Array) return "";

    if (nowEpoch <= 0) {
        nowEpoch = (int64_t)std::time(nullptr);
    }

    static const int kMaxCookies = 200;
    static const size_t kMaxBytes = 131072; // 128 KB cap

    std::string out = "# Netscape HTTP Cookie File\n";
    int validCount = 0;
    int expiredCount = 0;

    for (const auto& elem : arrVal.arrVal) {
        if (validCount >= kMaxCookies) break;
        if (elem.type != JsonVal::Object) continue;

        const JsonVal* pDomain = elem.Find("domain");
        const JsonVal* pName = elem.Find("name");
        const JsonVal* pValue = elem.Find("value");
        if (!pDomain || pDomain->type != JsonVal::String) continue;
        if (!pName || pName->type != JsonVal::String) continue;
        if (!pValue || pValue->type != JsonVal::String) continue;

        std::string domain = pDomain->strVal;
        std::string name = pName->strVal;
        std::string value = pValue->strVal;

        if (!IsValidCookieDomain(domain)) continue;
        if (!IsSafeCookieToken(name, 256, false)) continue;
        if (!IsSafeCookieToken(value, 8192, true)) continue;

        std::string path = "/";
        const JsonVal* pPath = elem.Find("path");
        if (pPath && pPath->type == JsonVal::String && !pPath->strVal.empty()) {
            if (!IsValidCookiePath(pPath->strVal)) continue;
            path = pPath->strVal;
        }

        bool includeSubdomains = (!domain.empty() && domain[0] == '.');
        const JsonVal* pHostOnly = elem.Find("hostOnly");
        if (pHostOnly && pHostOnly->type == JsonVal::Bool) {
            includeSubdomains = !pHostOnly->boolVal;
            if (includeSubdomains && domain[0] != '.') {
                domain = "." + domain;
            }
        }

        bool secure = false;
        const JsonVal* pSecure = elem.Find("secure");
        if (pSecure && pSecure->type == JsonVal::Bool) {
            secure = pSecure->boolVal;
        }

        int64_t expires = 0;
        const JsonVal* pExp = elem.Find("expirationDate");
        if (!pExp) pExp = elem.Find("expires");
        if (pExp && pExp->type == JsonVal::Number) {
            if (pExp->numVal < 0.0) {
                expiredCount++;
                continue;
            }
            expires = (int64_t)pExp->numVal;
            // Handle accidental millisecond epoch values from JS Date.now()
            if (expires > 100000000000LL) {
                expires /= 1000;
            }
            if (expires > 0 && expires < nowEpoch) {
                expiredCount++;
                continue;
            }
        } else if (pExp && pExp->type == JsonVal::String && !pExp->strVal.empty()) {
            try {
                double d = std::stod(pExp->strVal);
                if (d < 0.0) {
                    expiredCount++;
                    continue;
                }
                expires = (int64_t)d;
                if (expires > 100000000000LL) expires /= 1000;
                if (expires > 0 && expires < nowEpoch) {
                    expiredCount++;
                    continue;
                }
            } catch (...) {
                continue;
            }
        }

        std::string line = domain + "\t" + (includeSubdomains ? "TRUE" : "FALSE") + "\t"
                         + path + "\t" + (secure ? "TRUE" : "FALSE") + "\t"
                         + std::to_string(expires) + "\t" + name + "\t" + value + "\n";
        if (out.size() + line.size() > kMaxBytes) break;
        out += line;
        validCount++;
    }

    if (outValidCount) *outValidCount = validCount;
    if (outExpiredCount) *outExpiredCount = expiredCount;
    return (validCount > 0) ? out : "";
}

void ExtractCookiesFromJsonObject(const JsonVal& obj, const std::string& defaultCookies, bool defaultHadInvalid, std::string& outCookies, bool& outHadInvalid) {
    outCookies = defaultCookies;
    outHadInvalid = defaultHadInvalid;

    const JsonVal* pCookies = obj.Find("cookies");
    if (!pCookies) pCookies = obj.Find("cookiesTxt");
    if (!pCookies) pCookies = obj.Find("sessionCookies");
    if (!pCookies || pCookies->type == JsonVal::Null) {
        return;
    }

    int validCnt = 0;
    int expCnt = 0;
    if (pCookies->type == JsonVal::Array) {
        if (pCookies->arrVal.empty()) {
            outCookies.clear();
            return;
        }
        std::string norm = NormalizeJsonCookiesArray(*pCookies, &validCnt, &expCnt, 0);
        outCookies = norm;
        outHadInvalid = (validCnt == 0);
    } else if (pCookies->type == JsonVal::String) {
        std::string trimmed = pCookies->strVal;
        size_t first = trimmed.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) {
            outCookies.clear();
            return;
        }
        std::string norm = ExternalIPC::NormalizeNetscapeCookies(trimmed, &validCnt, &expCnt, 0);
        outCookies = norm;
        outHadInvalid = (validCnt == 0);
    } else {
        outCookies.clear();
        outHadInvalid = true;
    }
}

bool ExtractRequestFromJsonObject(const JsonVal& obj, int defaultFormat, const std::wstring& defaultReferer, const std::string& defaultCookies, bool defaultHadInvalidCookies, ExternalDownloadRequest& outReq) {
    const JsonVal* pUrl = obj.Find("url");
    if (!pUrl) pUrl = obj.Find("u");
    if (!pUrl) pUrl = obj.Find("link");
    if (!pUrl || pUrl->type != JsonVal::String) return false;

    std::wstring cleanUrl = Utils::ValidateAndSanitizeUrl(Utf8ToWide(pUrl->strVal));
    if (cleanUrl.empty()) return false;

    outReq.url = cleanUrl;
    outReq.formatCode = defaultFormat;
    outReq.referer = defaultReferer;
    ExtractCookiesFromJsonObject(obj, defaultCookies, defaultHadInvalidCookies, outReq.cookiesNetscape, outReq.hadInvalidOrExpiredCookies);

    const JsonVal* pTitle = obj.Find("title");
    if (!pTitle) pTitle = obj.Find("name");
    if (!pTitle) pTitle = obj.Find("filename");
    if (pTitle && pTitle->type == JsonVal::String) {
        outReq.title = Utils::Trim(Utf8ToWide(pTitle->strVal));
    }

    const JsonVal* pRef = obj.Find("referer");
    if (!pRef) pRef = obj.Find("ref");
    if (!pRef) pRef = obj.Find("origin");
    if (pRef && pRef->type == JsonVal::String) {
        std::wstring cleanRef = Utils::ValidateAndSanitizeUrl(Utf8ToWide(pRef->strVal));
        if (!cleanRef.empty()) outReq.referer = cleanRef;
    }

    const JsonVal* pFmt = obj.Find("format");
    if (!pFmt) pFmt = obj.Find("fmt");
    if (pFmt) {
        if (pFmt->type == JsonVal::Number) {
            int n = (int)pFmt->numVal;
            if (n >= 0 && n <= 3) outReq.formatCode = n;
        } else if (pFmt->type == JsonVal::String) {
            int fc = ExternalIPC::ParseFormatCode(Utf8ToWide(pFmt->strVal));
            if (fc >= 0) outReq.formatCode = fc;
        }
    }
    return true;
}

bool IsChromeExtensionOrigin(const std::string& lowOrigin) {
    // ^chrome-extension://[a-p]{32}$
    static const char kPrefix[] = "chrome-extension://";
    static const size_t kPrefixLen = sizeof(kPrefix) - 1; // 19
    if (lowOrigin.size() != kPrefixLen + 32) return false;
    if (lowOrigin.compare(0, kPrefixLen, kPrefix) != 0) return false;
    for (size_t i = kPrefixLen; i < lowOrigin.size(); ++i) {
        char c = lowOrigin[i];
        if (c < 'a' || c > 'p') return false;
    }
    return true;
}

bool IsFirefoxExtensionOrigin(const std::string& lowOrigin) {
    // ^moz-extension://[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$
    static const char kPrefix[] = "moz-extension://";
    static const size_t kPrefixLen = sizeof(kPrefix) - 1; // 16
    if (lowOrigin.size() != kPrefixLen + 36) return false;
    if (lowOrigin.compare(0, kPrefixLen, kPrefix) != 0) return false;
    for (size_t i = 0; i < 36; ++i) {
        char c = lowOrigin[kPrefixLen + i];
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (c != '-') return false;
        } else {
            bool isHex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
            if (!isHex) return false;
        }
    }
    return true;
}

void SendHttpResponse(SOCKET sock, int statusCode, const char* statusText, const std::string& origin, const std::string& bodyJson, bool isOptions = false, bool includeCors = true) {
    std::ostringstream hdr;
    hdr << "HTTP/1.1 " << statusCode << " " << statusText << "\r\n";
    if (includeCors) {
        if (origin.empty()) {
            hdr << "Access-Control-Allow-Origin: *\r\n";
        } else {
            hdr << "Access-Control-Allow-Origin: " << origin << "\r\n";
            hdr << "Vary: Origin\r\n";
        }
        hdr << "Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n";
        hdr << "Access-Control-Allow-Headers: Content-Type\r\n";
        hdr << "Access-Control-Allow-Private-Network: true\r\n";
    }
    hdr << "Cache-Control: no-store\r\n";
    hdr << "Connection: close\r\n";
    if (isOptions) {
        hdr << "Content-Length: 0\r\n\r\n";
    } else {
        hdr << "Content-Type: application/json; charset=utf-8\r\n";
        hdr << "Content-Length: " << bodyJson.size() << "\r\n\r\n";
        hdr << bodyJson;
    }
    std::string raw = hdr.str();
    size_t totalSent = 0;
    while (totalSent < raw.size()) {
        int sent = send(sock, raw.data() + totalSent, (int)(raw.size() - totalSent), 0);
        if (sent <= 0) break;
        totalSent += (size_t)sent;
    }
}

} // namespace

namespace ExternalIPC {

std::wstring PercentDecodeUtf8Bytes(const std::string& input, bool plusAsSpace) {
    std::string decoded;
    decoded.reserve(input.size());
    for (size_t i = 0; i < input.size(); ++i) {
        char c = input[i];
        if (plusAsSpace && c == '+') {
            decoded += ' ';
        } else if (c == '%' && i + 2 < input.size()) {
            int h1 = HexVal(input[i + 1]);
            int h2 = HexVal(input[i + 2]);
            if (h1 >= 0 && h2 >= 0) {
                decoded += (char)((h1 << 4) | h2);
                i += 2;
            } else {
                decoded += c;
            }
        } else {
            decoded += c;
        }
    }
    return Utf8ToWide(decoded);
}

std::wstring PercentDecodeUtf8(const std::wstring& input, bool plusAsSpace) {
    return PercentDecodeUtf8Bytes(WideToUtf8(input), plusAsSpace);
}

int ParseFormatCode(const std::wstring& fmtStr) {
    std::wstring low = Utils::Trim(fmtStr);
    for (wchar_t& c : low) c = towlower(c);
    if (low == L"0" || low == L"auto" || low == L"best") return 0;
    if (low == L"1" || low == L"mp4" || low == L"video") return 1;
    if (low == L"2" || low == L"mp3") return 2;
    if (low == L"3" || low == L"audio" || low == L"lossless") return 3;
    return -1;
}

bool ParseAvdUri(const std::wstring& rawUri, ExternalDownloadRequest& outReq) {
    outReq = ExternalDownloadRequest{};
    std::wstring u = Utils::Trim(rawUri);
    if (_wcsnicmp(u.c_str(), L"avd://", 6) != 0) {
        return false;
    }
    std::wstring rest = u.substr(6);
    while (!rest.empty() && rest.front() == L'/') {
        rest.erase(0, 1);
    }
    if (rest.empty()) return false;

    // Direct shorthand: avd://https://... or avd://https%3A%2F%2F...
    if (_wcsnicmp(rest.c_str(), L"http://", 7) == 0 || _wcsnicmp(rest.c_str(), L"https://", 8) == 0) {
        outReq.url = Utils::ValidateAndSanitizeUrl(rest);
        return !outReq.url.empty();
    }
    if (_wcsnicmp(rest.c_str(), L"http%3a", 7) == 0 || _wcsnicmp(rest.c_str(), L"https%3a", 8) == 0) {
        std::wstring dec = PercentDecodeUtf8(rest, false);
        outReq.url = Utils::ValidateAndSanitizeUrl(dec);
        return !outReq.url.empty();
    }

    size_t qPos = rest.find(L'?');
    std::wstring action = (qPos == std::wstring::npos) ? rest : rest.substr(0, qPos);
    while (!action.empty() && action.back() == L'/') action.pop_back();
    for (wchar_t& c : action) c = towlower(c);

    std::wstring query = (qPos == std::wstring::npos) ? L"" : rest.substr(qPos + 1);
    // Strip trailing '/' if browser appended one at the end of a bare host action
    if (!action.empty() && action != L"download" && action != L"add" && action != L"queue") {
        // Unknown action without explicit supported verb still checks ?url= cleanly if query exists
        if (query.empty()) return false;
    }

    ParseQueryStringIntoRequest(query, outReq);
    return !outReq.url.empty();
}

bool ParseExternalArgs(const std::vector<std::wstring>& args, std::vector<ExternalDownloadRequest>& outRequests, bool& outUnregister) {
    outRequests.clear();
    outUnregister = false;

    ExternalDownloadRequest flagReq;
    bool hasFlagData = false;

    for (size_t i = 0; i < args.size(); ++i) {
        std::wstring a = Utils::Trim(args[i]);
        if (a.empty()) continue;

        std::wstring low = a;
        for (wchar_t& c : low) c = towlower(c);

        if (low == L"--unregister-protocol") {
            outUnregister = true;
            continue;
        }
        if (low == L"--cleanup-old-exe") {
            if (i + 1 < args.size()) ++i; // Skip PID token
            continue;
        }

        if ((low == L"--url" || low == L"-u") && i + 1 < args.size()) {
            flagReq.url = Utils::ValidateAndSanitizeUrl(args[++i]);
            hasFlagData = true;
            continue;
        }
        if ((low == L"--title" || low == L"--name" || low == L"-n") && i + 1 < args.size()) {
            flagReq.title = Utils::Trim(args[++i]);
            hasFlagData = true;
            continue;
        }
        if ((low == L"--referer" || low == L"-r") && i + 1 < args.size()) {
            std::wstring ref = Utils::ValidateAndSanitizeUrl(args[++i]);
            if (!ref.empty()) flagReq.referer = ref;
            hasFlagData = true;
            continue;
        }
        if ((low == L"--format" || low == L"-f") && i + 1 < args.size()) {
            int fc = ParseFormatCode(args[++i]);
            if (fc >= 0) flagReq.formatCode = fc;
            hasFlagData = true;
            continue;
        }

        if (_wcsnicmp(a.c_str(), L"avd://", 6) == 0) {
            ExternalDownloadRequest req;
            if (ParseAvdUri(a, req)) {
                outRequests.push_back(std::move(req));
            }
            continue;
        }

        std::wstring directUrl = Utils::ValidateAndSanitizeUrl(a);
        if (!directUrl.empty()) {
            ExternalDownloadRequest req;
            req.url = directUrl;
            outRequests.push_back(std::move(req));
        }
    }

    if (hasFlagData && !flagReq.url.empty()) {
        outRequests.push_back(std::move(flagReq));
    }

    return !outRequests.empty() || outUnregister;
}

bool ParseDownloadJson(const std::string& jsonBody, std::vector<ExternalDownloadRequest>& outRequests) {
    outRequests.clear();
    JsonVal root;
    JsonParser parser(jsonBody);
    if (!parser.Parse(root)) {
        return false;
    }

    if (root.type == JsonVal::Array) {
        for (const auto& elem : root.arrVal) {
            if (elem.type == JsonVal::String) {
                std::wstring u = Utils::ValidateAndSanitizeUrl(Utf8ToWide(elem.strVal));
                if (!u.empty()) {
                    ExternalDownloadRequest req;
                    req.url = u;
                    outRequests.push_back(std::move(req));
                }
            } else if (elem.type == JsonVal::Object) {
                ExternalDownloadRequest req;
                if (ExtractRequestFromJsonObject(elem, -1, L"", "", false, req)) {
                    outRequests.push_back(std::move(req));
                }
            }
        }
        return !outRequests.empty();
    }

    if (root.type != JsonVal::Object) return false;

    int defaultFmt = -1;
    const JsonVal* pFmt = root.Find("format");
    if (!pFmt) pFmt = root.Find("fmt");
    if (pFmt) {
        if (pFmt->type == JsonVal::Number && (int)pFmt->numVal >= 0 && (int)pFmt->numVal <= 3) {
            defaultFmt = (int)pFmt->numVal;
        } else if (pFmt->type == JsonVal::String) {
            defaultFmt = ParseFormatCode(Utf8ToWide(pFmt->strVal));
        }
    }

    std::wstring defaultRef;
    const JsonVal* pRef = root.Find("referer");
    if (!pRef) pRef = root.Find("ref");
    if (pRef && pRef->type == JsonVal::String) {
        defaultRef = Utils::ValidateAndSanitizeUrl(Utf8ToWide(pRef->strVal));
    }

    std::string defaultCookies;
    bool defaultHadInvalidCookies = false;
    ExtractCookiesFromJsonObject(root, "", false, defaultCookies, defaultHadInvalidCookies);

    // Batch object arrays ("urls" or "items")
    const JsonVal* pItems = root.Find("items");
    if (pItems && pItems->type == JsonVal::Array) {
        for (const auto& elem : pItems->arrVal) {
            if (elem.type == JsonVal::Object) {
                ExternalDownloadRequest req;
                if (ExtractRequestFromJsonObject(elem, defaultFmt, defaultRef, defaultCookies, defaultHadInvalidCookies, req)) {
                    outRequests.push_back(std::move(req));
                }
            } else if (elem.type == JsonVal::String) {
                std::wstring u = Utils::ValidateAndSanitizeUrl(Utf8ToWide(elem.strVal));
                if (!u.empty()) {
                    ExternalDownloadRequest req;
                    req.url = u;
                    req.formatCode = defaultFmt;
                    req.referer = defaultRef;
                    req.cookiesNetscape = defaultCookies;
                    req.hadInvalidOrExpiredCookies = defaultHadInvalidCookies;
                    outRequests.push_back(std::move(req));
                }
            }
        }
    }

    const JsonVal* pUrls = root.Find("urls");
    if (pUrls && pUrls->type == JsonVal::Array) {
        for (const auto& elem : pUrls->arrVal) {
            if (elem.type == JsonVal::String) {
                std::wstring u = Utils::ValidateAndSanitizeUrl(Utf8ToWide(elem.strVal));
                if (!u.empty()) {
                    ExternalDownloadRequest req;
                    req.url = u;
                    req.formatCode = defaultFmt;
                    req.referer = defaultRef;
                    req.cookiesNetscape = defaultCookies;
                    req.hadInvalidOrExpiredCookies = defaultHadInvalidCookies;
                    outRequests.push_back(std::move(req));
                }
            }
        }
    }

    // Single URL fields on root object
    ExternalDownloadRequest single;
    if (ExtractRequestFromJsonObject(root, defaultFmt, defaultRef, defaultCookies, defaultHadInvalidCookies, single)) {
        outRequests.push_back(std::move(single));
    }

    return !outRequests.empty();
}

std::string SerializeRequestsJson(const std::vector<ExternalDownloadRequest>& requests) {
    std::ostringstream oss;
    oss << "{\"items\":[";
    for (size_t i = 0; i < requests.size(); ++i) {
        if (i > 0) oss << ",";
        oss << "{\"url\":\"" << JsonEscape(WideToUtf8(requests[i].url)) << "\"";
        if (!requests[i].title.empty()) {
            oss << ",\"title\":\"" << JsonEscape(WideToUtf8(requests[i].title)) << "\"";
        }
        if (!requests[i].referer.empty()) {
            oss << ",\"referer\":\"" << JsonEscape(WideToUtf8(requests[i].referer)) << "\"";
        }
        if (requests[i].formatCode >= 0) {
            oss << ",\"format\":" << requests[i].formatCode;
        }
        oss << "}";
    }
    oss << "]}";
    return oss.str();
}

bool RegisterAvdProtocolInHKCU(const std::wstring& exePath) {
    if (exePath.empty()) return false;

    HKEY hRoot = NULL;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Classes\\avd", 0, NULL,
                        REG_OPTION_NON_VOLATILE, KEY_SET_VALUE, NULL, &hRoot, NULL) != ERROR_SUCCESS) {
        return false;
    }

    const wchar_t* desc = L"URL:AVD Download Protocol";
    RegSetValueExW(hRoot, NULL, 0, REG_SZ, (const BYTE*)desc, (DWORD)((wcslen(desc) + 1) * sizeof(wchar_t)));
    const wchar_t* empty = L"";
    RegSetValueExW(hRoot, L"URL Protocol", 0, REG_SZ, (const BYTE*)empty, sizeof(wchar_t));
    RegCloseKey(hRoot);

    HKEY hIcon = NULL;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Classes\\avd\\DefaultIcon", 0, NULL,
                        REG_OPTION_NON_VOLATILE, KEY_SET_VALUE, NULL, &hIcon, NULL) == ERROR_SUCCESS) {
        std::wstring iconVal = L"\"" + exePath + L"\",0";
        RegSetValueExW(hIcon, NULL, 0, REG_SZ, (const BYTE*)iconVal.c_str(), (DWORD)((iconVal.length() + 1) * sizeof(wchar_t)));
        RegCloseKey(hIcon);
    }

    HKEY hCmd = NULL;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Classes\\avd\\shell\\open\\command", 0, NULL,
                        REG_OPTION_NON_VOLATILE, KEY_SET_VALUE, NULL, &hCmd, NULL) != ERROR_SUCCESS) {
        return false;
    }
    std::wstring cmdVal = L"\"" + exePath + L"\" \"%1\"";
    LONG rc = RegSetValueExW(hCmd, NULL, 0, REG_SZ, (const BYTE*)cmdVal.c_str(), (DWORD)((cmdVal.length() + 1) * sizeof(wchar_t)));
    RegCloseKey(hCmd);

    return (rc == ERROR_SUCCESS);
}

bool UnregisterAvdProtocolInHKCU() {
    LONG rc = RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\avd");
    return (rc == ERROR_SUCCESS || rc == ERROR_FILE_NOT_FOUND);
}

bool IsAllowedHttpOrigin(const std::string& originHeader) {
    if (originHeader.empty()) return false;

    std::string low = originHeader;
    for (char& c : low) c = (char)tolower((unsigned char)c);

    if (IsChromeExtensionOrigin(low) || IsFirefoxExtensionOrigin(low)) {
        return true;
    }
    return false; // Block all untrusted web/null/local origins from triggering downloads
}

std::string NormalizeNetscapeCookies(const std::string& rawNetscape, int* outValidCount, int* outExpiredCount, int64_t nowEpoch) {
    if (outValidCount) *outValidCount = 0;
    if (outExpiredCount) *outExpiredCount = 0;
    if (rawNetscape.empty()) return "";

    if (nowEpoch <= 0) {
        nowEpoch = (int64_t)std::time(nullptr);
    }

    static const int kMaxCookies = 200;
    static const size_t kMaxBytes = 131072; // 128 KB cap

    std::string out = "# Netscape HTTP Cookie File\n";
    int validCount = 0;
    int expiredCount = 0;

    std::istringstream iss(rawNetscape);
    std::string line;
    while (std::getline(iss, line)) {
        if (validCount >= kMaxCookies) break;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;

        // Support curl/Netscape "#HttpOnly_" prefix by stripping it cleanly to domain column
        if (line.compare(0, 10, "#HttpOnly_") == 0) {
            line = line.substr(10);
        } else if (line[0] == '#') {
            continue;
        }

        // Exact 7 tab-separated columns: domain, includeSubdomains, path, secure, expires, name, value
        std::vector<std::string> cols;
        size_t start = 0;
        for (int c = 0; c < 6; ++c) {
            size_t tab = line.find('\t', start);
            if (tab == std::string::npos) break;
            cols.push_back(line.substr(start, tab - start));
            start = tab + 1;
        }
        if (cols.size() != 6) continue;
        cols.push_back(line.substr(start)); // value (may be empty)

        const std::string& domain = cols[0];
        std::string subFlag = cols[1];
        const std::string& path = cols[2];
        std::string secFlag = cols[3];
        const std::string& expStr = cols[4];
        const std::string& name = cols[5];
        const std::string& value = cols[6];

        if (!IsValidCookieDomain(domain)) continue;
        if (!IsValidCookiePath(path)) continue;
        if (!IsSafeCookieToken(name, 256, false)) continue;
        if (!IsSafeCookieToken(value, 8192, true)) continue;

        for (char& ch : subFlag) ch = (char)toupper((unsigned char)ch);
        for (char& ch : secFlag) ch = (char)toupper((unsigned char)ch);
        if ((subFlag != "TRUE" && subFlag != "FALSE") || (secFlag != "TRUE" && secFlag != "FALSE")) {
            continue;
        }

        int64_t expires = 0;
        if (!expStr.empty()) {
            bool allDigits = true;
            size_t dStart = (expStr[0] == '-') ? 1 : 0;
            if (dStart >= expStr.size()) allDigits = false;
            for (size_t i = dStart; i < expStr.size(); ++i) {
                if (!isdigit((unsigned char)expStr[i])) {
                    allDigits = false;
                    break;
                }
            }
            if (!allDigits) continue;
            try {
                expires = std::stoll(expStr);
            } catch (...) {
                continue;
            }
            if (expires < 0) {
                expiredCount++;
                continue;
            }
            if (expires > 100000000000LL) expires /= 1000;
            if (expires > 0 && expires < nowEpoch) {
                expiredCount++;
                continue;
            }
        }

        std::string cleanLine = domain + "\t" + subFlag + "\t" + path + "\t" + secFlag + "\t"
                              + std::to_string(expires) + "\t" + name + "\t" + value + "\n";
        if (out.size() + cleanLine.size() > kMaxBytes) break;
        out += cleanLine;
        validCount++;
    }

    if (outValidCount) *outValidCount = validCount;
    if (outExpiredCount) *outExpiredCount = expiredCount;
    return (validCount > 0) ? out : "";
}

} // namespace ExternalIPC

ExternalHttpServer::ExternalHttpServer() {
}

ExternalHttpServer::~ExternalHttpServer() {
    Stop();
}

bool ExternalHttpServer::Start(HWND hMainWnd, QueueManager* pQueueMgr, unsigned short port) {
    if (m_running.load()) return true;
    m_hMainWnd = hMainWnd;
    m_pQueueMgr = pQueueMgr;
    m_port = port;

    WSADATA wsa = { 0 };
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        return false;
    }
    m_wsaInitialized = true;

    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) {
        WSACleanup();
        m_wsaInitialized = false;
        return false;
    }

    BOOL excl = TRUE;
    setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&excl, sizeof(excl));

    sockaddr_in addr = { 0 };
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK); // Strictly 127.0.0.1 loopback only
    addr.sin_port = htons(m_port);

    if (bind(s, (sockaddr*)&addr, sizeof(addr)) == SOCKET_ERROR || listen(s, 16) == SOCKET_ERROR) {
        closesocket(s);
        WSACleanup();
        m_wsaInitialized = false;
        return false;
    }

    m_listenSocket = (uintptr_t)s;
    m_running = true;
    m_acceptThread = std::thread([this]() { ServerLoop(); });
    return true;
}

void ExternalHttpServer::Stop() {
    bool wasRunning = m_running.exchange(false);
    SOCKET s = (SOCKET)m_listenSocket;
    m_listenSocket = (uintptr_t)INVALID_SOCKET;
    if (s != INVALID_SOCKET) {
        closesocket(s);
    }
    if (m_acceptThread.joinable()) {
        m_acceptThread.join();
    }
    if (wasRunning || m_wsaInitialized) {
        WSACleanup();
        m_wsaInitialized = false;
    }
    std::lock_guard<std::mutex> lock(m_tasksMutex);
    m_pendingTasks.clear();
}

std::shared_ptr<ExternalDispatchTask> ExternalHttpServer::TakePendingTask(uint64_t taskId) {
    std::lock_guard<std::mutex> lock(m_tasksMutex);
    for (auto it = m_pendingTasks.begin(); it != m_pendingTasks.end(); ++it) {
        if (it->first == taskId) {
            auto task = it->second;
            m_pendingTasks.erase(it);
            return task;
        }
    }
    return nullptr;
}

std::shared_ptr<ExternalDispatchTask> ExternalHttpServer::DispatchToUiAndWait(std::vector<ExternalDownloadRequest> requests, DWORD waitMs) {
    auto task = std::make_shared<ExternalDispatchTask>();
    task->requests = std::move(requests);

    uint64_t id = 0;
    {
        std::lock_guard<std::mutex> lock(m_tasksMutex);
        id = m_nextTaskId++;
        m_pendingTasks.emplace_back(id, task);
    }

    if (!PostMessageW(m_hMainWnd, WM_AVD_EXTERNAL_ADD, (WPARAM)id, 0)) {
        TakePendingTask(id);
        return nullptr;
    }

    std::unique_lock<std::mutex> lock(task->mutex);
    task->cv.wait_for(lock, std::chrono::milliseconds(waitMs), [&]() { return task->completed; });
    return task;
}

void ExternalHttpServer::ServerLoop() {
    while (m_running.load()) {
        SOCKET ls = (SOCKET)m_listenSocket;
        if (ls == INVALID_SOCKET) break;

        sockaddr_in clientAddr = { 0 };
        int addrLen = sizeof(clientAddr);
        SOCKET client = accept(ls, (sockaddr*)&clientAddr, &addrLen);
        if (client == INVALID_SOCKET) {
            if (!m_running.load()) break;
            continue;
        }
        HandleClient((uintptr_t)client);
    }
}

void ExternalHttpServer::HandleClient(uintptr_t clientSocket) {
    SOCKET sock = (SOCKET)clientSocket;
    DWORD timeoutMs = 2000;
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, (const char*)&timeoutMs, sizeof(timeoutMs));
    setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, (const char*)&timeoutMs, sizeof(timeoutMs));

    std::string rawReq;
    char buf[4096];
    size_t headerEnd = std::string::npos;
    size_t contentLen = 0;
    bool headersParsed = false;

    while (rawReq.size() < 1048576) {
        int n = recv(sock, buf, sizeof(buf), 0);
        if (n <= 0) break;
        rawReq.append(buf, n);

        if (!headersParsed) {
            headerEnd = rawReq.find("\r\n\r\n");
            if (headerEnd != std::string::npos) {
                headersParsed = true;
                std::string headersPart = rawReq.substr(0, headerEnd);
                std::istringstream clStream(headersPart);
                std::string clLine;
                std::getline(clStream, clLine); // skip request line
                while (std::getline(clStream, clLine)) {
                    if (!clLine.empty() && clLine.back() == '\r') clLine.pop_back();
                    size_t colon = clLine.find(':');
                    if (colon == std::string::npos) continue;
                    std::string hk = clLine.substr(0, colon);
                    for (char& c : hk) c = (char)tolower((unsigned char)c);
                    if (hk == "content-length") {
                        std::string valStr = clLine.substr(colon + 1);
                        try {
                            contentLen = (size_t)std::stoul(valStr);
                        } catch (...) {
                            contentLen = 0;
                        }
                        if (contentLen > 1048576) contentLen = 1048576;
                        break;
                    }
                }
            }
        }

        if (headersParsed) {
            size_t bodyReceived = rawReq.size() - (headerEnd + 4);
            if (bodyReceived >= contentLen) {
                break;
            }
        }
    }

    if (!headersParsed) {
        closesocket(sock);
        return;
    }

    std::string headersPart = rawReq.substr(0, headerEnd);
    std::string body = (rawReq.size() > headerEnd + 4) ? rawReq.substr(headerEnd + 4, contentLen) : "";

    size_t firstLineEnd = headersPart.find("\r\n");
    std::string reqLine = (firstLineEnd == std::string::npos) ? headersPart : headersPart.substr(0, firstLineEnd);

    std::string method, target;
    {
        std::istringstream rl(reqLine);
        rl >> method >> target;
    }

    // Extract Origin and Content-Type headers
    std::string origin;
    bool hasDuplicateOrigin = false;
    bool seenOrigin = false;
    std::string contentType;
    {
        std::istringstream hs(headersPart);
        std::string line;
        std::getline(hs, line); // skip request line
        while (std::getline(hs, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            size_t colon = line.find(':');
            if (colon == std::string::npos) continue;
            std::string k = line.substr(0, colon);
            std::string v = line.substr(colon + 1);
            for (char& c : k) c = (char)tolower((unsigned char)c);
            size_t firstNonWs = v.find_first_not_of(" \t");
            size_t lastNonWs = v.find_last_not_of(" \t");
            v = (firstNonWs == std::string::npos) ? "" : v.substr(firstNonWs, lastNonWs - firstNonWs + 1);
            if (k == "origin") {
                if (seenOrigin) hasDuplicateOrigin = true;
                seenOrigin = true;
                origin = v;
            } else if (k == "content-type") {
                contentType = v;
            }
        }
    }

    if (hasDuplicateOrigin || (seenOrigin && !ExternalIPC::IsAllowedHttpOrigin(origin))) {
        SendHttpResponse(sock, 403, "Forbidden", "", "{\"ok\":false,\"error\":\"Untrusted origin\"}", false, false);
        closesocket(sock);
        return;
    }

    if (_stricmp(method.c_str(), "OPTIONS") == 0) {
        SendHttpResponse(sock, 204, "No Content", origin, "", true);
        closesocket(sock);
        return;
    }

    std::string path = target;
    std::string query;
    size_t qPos = target.find('?');
    if (qPos != std::string::npos) {
        path = target.substr(0, qPos);
        query = target.substr(qPos + 1);
    }

    if (_stricmp(method.c_str(), "GET") == 0 && (path == "/" || path == "/ping" || path == "/status")) {
        int active = 0, queued = 0, completed = 0;
        bool paused = false;
        if (m_pQueueMgr) {
            m_pQueueMgr->GetCounts(active, queued, completed);
            paused = m_pQueueMgr->IsPaused();
        }
        std::ostringstream json;
        json << "{\"ok\":true,\"app\":\"AVD\",\"version\":\"" << AVD_VERSION_SHORT << "\""
             << ",\"status\":\"ready\""
             << ",\"paused\":" << (paused ? "true" : "false")
             << ",\"active\":" << active
             << ",\"queued\":" << queued
             << ",\"completed\":" << completed
             << ",\"port\":" << m_port
             << ",\"protocol\":\"avd://\""
             << ",\"cookiesSupported\":true}";
        SendHttpResponse(sock, 200, "OK", origin, json.str());
        closesocket(sock);
        return;
    }

    if (path == "/download" || path == "/add" || path == "/queue") {
        std::vector<ExternalDownloadRequest> requests;

        if (!query.empty()) {
            ExternalDownloadRequest req;
            ParseQueryStringIntoRequest(Utf8ToWide(query), req);
            if (!req.url.empty()) {
                requests.push_back(std::move(req));
            }
        }

        if (!body.empty()) {
            std::string trimmedBody = body;
            size_t bFirst = trimmedBody.find_first_not_of(" \t\r\n");
            bool looksLikeJson = (bFirst != std::string::npos && (trimmedBody[bFirst] == '{' || trimmedBody[bFirst] == '['));
            std::string ctLow = contentType;
            for (char& c : ctLow) c = (char)tolower((unsigned char)c);

            if (looksLikeJson || ctLow.find("application/json") != std::string::npos) {
                std::vector<ExternalDownloadRequest> jsonReqs;
                if (ExternalIPC::ParseDownloadJson(body, jsonReqs)) {
                    for (auto& r : jsonReqs) requests.push_back(std::move(r));
                }
            } else if (ctLow.find("application/x-www-form-urlencoded") != std::string::npos) {
                ExternalDownloadRequest req;
                ParseQueryStringIntoRequest(Utf8ToWide(body), req);
                if (!req.url.empty()) requests.push_back(std::move(req));
            } else {
                auto urls = Utils::ExtractAllUrls(Utf8ToWide(body));
                for (const auto& u : urls) {
                    ExternalDownloadRequest req;
                    req.url = u;
                    requests.push_back(std::move(req));
                }
            }
        }

        if (requests.empty()) {
            SendHttpResponse(sock, 400, "Bad Request", origin, "{\"ok\":false,\"error\":\"No valid http/https URL provided\"}");
            closesocket(sock);
            return;
        }

        auto task = DispatchToUiAndWait(std::move(requests), 2500);
        if (!task) {
            SendHttpResponse(sock, 503, "Service Unavailable", origin, "{\"ok\":false,\"error\":\"AVD window is unavailable\"}");
            closesocket(sock);
            return;
        }

        std::lock_guard<std::mutex> lock(task->mutex);
        if (!task->completed) {
            SendHttpResponse(sock, 202, "Accepted", origin, "{\"ok\":true,\"status\":\"pending\"}");
        } else if (task->result.missingPrereqs) {
            SendHttpResponse(sock, 500, "Internal Server Error", origin, "{\"ok\":false,\"error\":\"Required yt-dlp/deno/ffmpeg components are missing\"}");
        } else {
            std::ostringstream json;
            json << "{\"ok\":true"
                 << ",\"queued\":" << task->result.queuedCount
                 << ",\"duplicates\":" << task->result.duplicateCount
                 << ",\"invalid\":" << task->result.invalidCount
                 << ",\"paused\":" << (task->result.paused ? "true" : "false")
                 << "}";
            SendHttpResponse(sock, 200, "OK", origin, json.str());
        }
        closesocket(sock);
        return;
    }

    SendHttpResponse(sock, 404, "Not Found", origin, "{\"ok\":false,\"error\":\"Unknown endpoint\"}");
    closesocket(sock);
}
