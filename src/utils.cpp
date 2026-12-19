#include "utils.h"
#include <shlobj.h>
#include <shlwapi.h>
#include <commdlg.h>
#include <cwctype>
#include <sstream>
#include <iomanip>
#include <algorithm>
#include <vector>

namespace Utils {

std::wstring GetAppDir() {
    wchar_t buffer[MAX_PATH];
    DWORD len = GetModuleFileNameW(NULL, buffer, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        return L"";
    }
    for (int i = (int)len - 1; i >= 0; --i) {
        if (buffer[i] == L'\\' || buffer[i] == L'/') {
            buffer[i] = L'\0';
            break;
        }
    }
    return std::wstring(buffer);
}

std::wstring GetParentDir(const std::wstring& path) {
    if (path.empty()) return L"";
    size_t lastSlash = path.find_last_of(L"\\/");
    if (lastSlash != std::wstring::npos) {
        return path.substr(0, lastSlash);
    }
    return L"";
}

bool FileExists(const std::wstring& path) {
    if (path.empty()) return false;
    DWORD attrs = GetFileAttributesW(path.c_str());
    return (attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY));
}

bool DirectoryExists(const std::wstring& path) {
    if (path.empty()) return false;
    DWORD attrs = GetFileAttributesW(path.c_str());
    return (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY));
}

bool EnsureDirectoryExists(const std::wstring& path) {
    if (path.empty()) return false;
    if (DirectoryExists(path)) return true;
    int res = SHCreateDirectoryExW(NULL, path.c_str(), NULL);
    return (res == ERROR_SUCCESS || res == ERROR_FILE_EXISTS || res == ERROR_ALREADY_EXISTS);
}

std::wstring GetFileExtension(const std::wstring& path) {
    size_t dot = path.find_last_of(L".");
    if (dot == std::wstring::npos) return L"";
    size_t slash = path.find_last_of(L"\\/");
    if (slash == std::wstring::npos || dot > slash) {
        return path.substr(dot);
    }
    return L"";
}

std::wstring GetFilenameFromPath(const std::wstring& path) {
    size_t slash = path.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        return path.substr(slash + 1);
    }
    return path;
}

std::wstring NormalizePath(const std::wstring& path) {
    std::wstring p = Trim(path);
    while (!p.empty() && (p.front() == L'\"' || p.front() == L'\'')) p.erase(0, 1);
    while (!p.empty() && (p.back() == L'\"' || p.back() == L'\'')) p.pop_back();
    for (wchar_t& ch : p) {
        if (ch == L'/') ch = L'\\';
    }
    while (p.length() > 3 && p.back() == L'\\') {
        p.pop_back();
    }
    wchar_t full[MAX_PATH] = { 0 };
    if (!p.empty() && GetFullPathNameW(p.c_str(), MAX_PATH, full, NULL) > 0) {
        return std::wstring(full);
    }
    return p;
}

bool PathsEqual(const std::wstring& p1, const std::wstring& p2) {
    std::wstring n1 = NormalizePath(p1);
    std::wstring n2 = NormalizePath(p2);
    if (n1.empty() || n2.empty()) return false;
    return (_wcsicmp(n1.c_str(), n2.c_str()) == 0);
}

std::wstring ReadTextFile(const std::wstring& filePath) {
    HANDLE hFile = CreateFileW(filePath.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE) {
        return L"";
    }

    LARGE_INTEGER size;
    if (!GetFileSizeEx(hFile, &size) || size.QuadPart == 0 || size.QuadPart > 10 * 1024 * 1024) {
        CloseHandle(hFile);
        return L"";
    }

    DWORD bytesToRead = (DWORD)size.QuadPart;
    std::vector<char> buffer(bytesToRead + 2, 0);
    DWORD bytesRead = 0;
    if (!ReadFile(hFile, buffer.data(), bytesToRead, &bytesRead, NULL) || bytesRead == 0) {
        CloseHandle(hFile);
        return L"";
    }
    CloseHandle(hFile);

    const unsigned char* ubuf = (const unsigned char*)buffer.data();
    if (bytesRead >= 3 && ubuf[0] == 0xEF && ubuf[1] == 0xBB && ubuf[2] == 0xBF) {
        int wlen = MultiByteToWideChar(CP_UTF8, 0, buffer.data() + 3, bytesRead - 3, NULL, 0);
        if (wlen > 0) {
            std::wstring res(wlen, L'\0');
            MultiByteToWideChar(CP_UTF8, 0, buffer.data() + 3, bytesRead - 3, &res[0], wlen);
            return res;
        }
    }

    int wlen = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, buffer.data(), bytesRead, NULL, 0);
    if (wlen > 0) {
        std::wstring res(wlen, L'\0');
        MultiByteToWideChar(CP_UTF8, 0, buffer.data(), bytesRead, &res[0], wlen);
        return res;
    }

    wlen = MultiByteToWideChar(CP_ACP, 0, buffer.data(), bytesRead, NULL, 0);
    if (wlen > 0) {
        std::wstring res(wlen, L'\0');
        MultiByteToWideChar(CP_ACP, 0, buffer.data(), bytesRead, &res[0], wlen);
        return res;
    }

    return L"";
}

std::wstring BrowseForFile(HWND owner, const std::wstring& filter, const std::wstring& title) {
    wchar_t szFile[MAX_PATH] = { 0 };
    OPENFILENAMEW ofn = { 0 };
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = filter.c_str();
    ofn.lpstrFile = szFile;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrTitle = title.c_str();
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;

    if (GetOpenFileNameW(&ofn)) {
        return std::wstring(szFile);
    }
    return L"";
}

std::wstring Trim(const std::wstring& str) {
    if (str.empty()) return L"";
    size_t first = str.find_first_not_of(L" \t\r\n");
    if (first == std::wstring::npos) return L"";
    size_t last = str.find_last_not_of(L" \t\r\n");
    return str.substr(first, last - first + 1);
}

std::wstring ValidateAndSanitizeUrl(const std::wstring& raw) {
    if (raw.empty() || raw.length() > 4096) {
        return L"";
    }

    std::wstring line = Trim(raw);
    if (line.length() < 8 || line.length() > 4096) {
        return L"";
    }

    bool validProtocol = false;
    if (line.rfind(L"http://", 0) == 0 ||
        line.rfind(L"https://", 0) == 0 ||
        line.rfind(L"rtmp://", 0) == 0 ||
        line.rfind(L"ftp://", 0) == 0) {
        validProtocol = true;
    }

    if (!validProtocol) {
        return L"";
    }

    for (wchar_t ch : line) {
        if (ch <= 32 || ch == 127 || ch == L'\"') {
            return L"";
        }
    }

    if (line.find(L'.') == std::wstring::npos && line.find(L':', 8) == std::wstring::npos) {
        return L"";
    }

    return line;
}

bool IsSameUrl(const std::wstring& u1, const std::wstring& u2) {
    std::wstring s1 = Trim(u1);
    std::wstring s2 = Trim(u2);
    while (!s1.empty() && s1.back() == L'/') s1.pop_back();
    while (!s2.empty() && s2.back() == L'/') s2.pop_back();
    if (s1.length() != s2.length()) return false;
    for (size_t i = 0; i < s1.length(); ++i) {
        if (towlower(s1[i]) != towlower(s2[i])) return false;
    }
    return true;
}

std::vector<std::wstring> ExtractAllUrls(const std::wstring& text) {
    std::vector<std::wstring> urls;
    if (text.empty() || text.length() > 2000000) {
        return urls;
    }

    size_t pos = 0;
    while (pos < text.length()) {
        size_t httpPos = text.find(L"http://", pos);
        size_t httpsPos = text.find(L"https://", pos);

        size_t startPos = std::wstring::npos;
        if (httpPos != std::wstring::npos && httpsPos != std::wstring::npos) {
            startPos = (std::min)(httpPos, httpsPos);
        } else if (httpPos != std::wstring::npos) {
            startPos = httpPos;
        } else if (httpsPos != std::wstring::npos) {
            startPos = httpsPos;
        } else {
            break;
        }

        // Find end of URL (whitespace, quotes, angle brackets, or control chars)
        size_t endPos = startPos;
        while (endPos < text.length()) {
            wchar_t ch = text[endPos];
            if (ch <= 32 || ch == 127 || ch == L'\"' || ch == L'\'' || ch == L'<' || ch == L'>') {
                break;
            }
            endPos++;
        }

        std::wstring rawUrl = text.substr(startPos, endPos - startPos);

        // Strip trailing punctuation often found in text files
        while (!rawUrl.empty()) {
            wchar_t back = rawUrl.back();
            if (back == L'.' || back == L',' || back == L')' || back == L']' || back == L';') {
                rawUrl.pop_back();
            } else {
                break;
            }
        }

        std::wstring clean = ValidateAndSanitizeUrl(rawUrl);
        if (!clean.empty()) {
            urls.push_back(clean);
        }

        pos = (endPos > startPos) ? endPos : (startPos + 1);
    }
    return urls;
}

std::wstring SanitizeFilename(const std::wstring& name) {
    std::wstring trimmed = Trim(name);
    if (trimmed.empty()) return L"video1";

    std::wstring result;
    result.reserve(trimmed.length());

    // Keep only basic universal characters: a-z, A-Z, 0-9, .
    // Replace all other characters with '_'
    for (wchar_t ch : trimmed) {
        bool isBasic = (ch >= L'a' && ch <= L'z') ||
                       (ch >= L'A' && ch <= L'Z') ||
                       (ch >= L'0' && ch <= L'9') ||
                       (ch == L'.');
        if (isBasic) {
            result.push_back(ch);
        } else {
            result.push_back(L'_');
        }
    }

    // Collapse multiple consecutive underscores
    std::wstring collapsed;
    collapsed.reserve(result.length());
    bool prevUnder = false;
    for (wchar_t ch : result) {
        if (ch == L'_') {
            if (!prevUnder) {
                collapsed.push_back(ch);
                prevUnder = true;
            }
        } else {
            collapsed.push_back(ch);
            prevUnder = false;
        }
    }
    result = collapsed;

    // Remove leading/trailing dots and underscores
    size_t start = result.find_first_not_of(L"._");
    if (start == std::wstring::npos) return L"video1";
    size_t end = result.find_last_not_of(L"._");
    result = result.substr(start, end - start + 1);

    // Enforce max safe length (150 chars) to prevent filesystem path overflows
    if (result.length() > 150) {
        result = result.substr(0, 150);
        while (!result.empty() && (result.back() == L'.' || result.back() == L'_')) {
            result.pop_back();
        }
    }

    if (result.empty()) return L"video1";

    // Check Windows reserved device names
    std::wstring upper = result;
    for (auto& c : upper) c = towupper(c);
    const wchar_t* reserved[] = {
        L"CON", L"PRN", L"AUX", L"NUL",
        L"COM1", L"COM2", L"COM3", L"COM4", L"COM5", L"COM6", L"COM7", L"COM8", L"COM9",
        L"LPT1", L"LPT2", L"LPT3", L"LPT4", L"LPT5", L"LPT6", L"LPT7", L"LPT8", L"LPT9"
    };
    for (const wchar_t* res : reserved) {
        if (upper == res) {
            result = L"_" + result;
            break;
        }
    }

    return result;
}

std::wstring ExtractCleanTitleFromUrl(const std::wstring& url) {
    std::wstring u = Trim(url);
    if (u.empty()) return L"";

    // Strip fragment (#...) and query (?...)
    size_t hashPos = u.find(L'#');
    if (hashPos != std::wstring::npos) u = u.substr(0, hashPos);
    size_t qPos = u.find(L'?');
    if (qPos != std::wstring::npos) u = u.substr(0, qPos);

    // Check if this looks like a direct video/stream URL (.m3u8, .mpd, .mp4, :hls:, etc.)
    std::wstring lowerU = u;
    for (auto& c : lowerU) c = towlower(c);

    bool isDirectStream = (lowerU.find(L".m3u8") != std::wstring::npos ||
                           lowerU.find(L".mpd") != std::wstring::npos ||
                           lowerU.find(L".mp4") != std::wstring::npos ||
                           lowerU.find(L".webm") != std::wstring::npos ||
                           lowerU.find(L".mkv") != std::wstring::npos ||
                           lowerU.find(L".ts") != std::wstring::npos ||
                           lowerU.find(L":hls:") != std::wstring::npos ||
                           lowerU.find(L":manifest") != std::wstring::npos ||
                           lowerU.find(L"/manifest") != std::wstring::npos);

    // If it's a standard web portal like YouTube, Vimeo, Twitch, etc., return empty so yt-dlp extracts metadata title
    if (!isDirectStream ||
        lowerU.find(L"youtube.com") != std::wstring::npos ||
        lowerU.find(L"youtu.be") != std::wstring::npos ||
        lowerU.find(L"vimeo.com") != std::wstring::npos ||
        lowerU.find(L"twitch.tv") != std::wstring::npos ||
        lowerU.find(L"tiktok.com") != std::wstring::npos ||
        lowerU.find(L"twitter.com") != std::wstring::npos ||
        lowerU.find(L"x.com") != std::wstring::npos) {
        return L"";
    }

    // Split path by slashes
    std::vector<std::wstring> segments;
    size_t start = 0;
    while (start < u.length()) {
        size_t slash = u.find_first_of(L"/\\", start);
        if (slash == std::wstring::npos) {
            std::wstring seg = u.substr(start);
            if (!seg.empty()) segments.push_back(seg);
            break;
        }
        if (slash > start) {
            segments.push_back(u.substr(start, slash - start));
        }
        start = slash + 1;
    }

    if (segments.empty()) return L"";

    // Candidate segment is initially the last segment
    std::wstring candidate = segments.back();

    // Strip HLS/DASH colon directives like ":hls:manifest.m3u8" or ":hls:..."
    size_t colonPos = candidate.find(L':');
    if (colonPos != std::wstring::npos) {
        std::wstring preColon = candidate.substr(0, colonPos);
        if (!preColon.empty()) {
            candidate = preColon;
        }
    }

    // Check if the segment is a generic playlist/manifest name (e.g. manifest.m3u8, master.m3u8, index.m3u8)
    auto IsGenericManifest = [](const std::wstring& s) {
        std::wstring low = s;
        for (auto& c : low) c = towlower(c);
        return (low.rfind(L"manifest", 0) == 0 ||
                low.rfind(L"master", 0) == 0 ||
                low.rfind(L"index", 0) == 0 ||
                low.rfind(L"playlist", 0) == 0 ||
                low.rfind(L"stream", 0) == 0 ||
                low.rfind(L"chunk", 0) == 0 ||
                low == L"hls" || low == L"dash");
    };

    if (IsGenericManifest(candidate) && segments.size() >= 2) {
        // Look backwards for a meaningful segment
        for (int i = (int)segments.size() - 2; i >= 0; --i) {
            std::wstring prevSeg = segments[i];
            size_t prevColon = prevSeg.find(L':');
            if (prevColon != std::wstring::npos) {
                prevSeg = prevSeg.substr(0, prevColon);
            }
            if (!prevSeg.empty() && !IsGenericManifest(prevSeg)) {
                candidate = prevSeg;
                break;
            }
        }
    }

    // Strip common media extensions from candidate so it doesn't duplicate
    const wchar_t* exts[] = { L".mp4", L".m3u8", L".mpd", L".webm", L".mkv", L".ts", L".m4v", L".flv", L".avi" };
    for (const wchar_t* e : exts) {
        size_t elen = wcslen(e);
        if (candidate.length() > elen) {
            std::wstring tail = candidate.substr(candidate.length() - elen);
            for (auto& c : tail) c = towlower(c);
            if (tail == e) {
                candidate = candidate.substr(0, candidate.length() - elen);
                break;
            }
        }
    }

    // Sanitize with basic characters
    std::wstring safe = SanitizeFilename(candidate);
    if (safe.empty() || (safe == L"video1" && candidate != L"video1")) {
        return L"";
    }

    // Avoid using a bare UUID/hex-hash as title if it looks like a session token (e.g. 32-char hex)
    if (safe.length() >= 32) {
        bool allHex = true;
        for (wchar_t c : safe) {
            if (!iswxdigit(c) && c != L'-' && c != L'_') { allHex = false; break; }
        }
        if (allHex) return L"";
    }

    return safe;
}

std::wstring PrepareInitialAutoname(const std::wstring& raw) {
    std::wstring str = Trim(raw);
    if (str.empty()) return L"video1";

    // Strip leading negative minus if pure negative number, e.g. "-5" -> "5"
    if (str[0] == L'-' && str.length() > 1) {
        bool allDigits = true;
        for (size_t k = 1; k < str.length(); ++k) {
            if (!iswdigit(str[k])) { allDigits = false; break; }
        }
        if (allDigits) {
            str = str.substr(1);
        }
    }

    // Find trailing digits
    int i = (int)str.length() - 1;
    while (i >= 0 && iswdigit(str[i])) {
        i--;
    }

    // If there ARE trailing digits (e.g. "64", "Guide video33", "Guide video 33", "Guide video-33", "0")
    if (i < (int)str.length() - 1) {
        return str;
    }

    // If there are NO trailing digits (e.g. "Guide video", "Guide_video", "Guide-video")
    if (!str.empty() && (str.back() == L'-' || str.back() == L'_')) {
        return str + L"1";
    }

    return str + L" 1";
}

std::wstring IncrementAutoname(const std::wstring& current) {
    std::wstring str = Trim(current);
    if (str.empty()) return L"video1";

    // If pure negative number, ignore negative sign
    if (str[0] == L'-' && str.length() > 1) {
        bool allDigits = true;
        for (size_t k = 1; k < str.length(); ++k) {
            if (!iswdigit(str[k])) { allDigits = false; break; }
        }
        if (allDigits) {
            str = str.substr(1);
        }
    }

    // Find trailing digits
    int i = (int)str.length() - 1;
    while (i >= 0 && iswdigit(str[i])) {
        i--;
    }

    // If no trailing digits found
    if (i == (int)str.length() - 1) {
        if (!str.empty() && (str.back() == L'-' || str.back() == L'_')) {
            return str + L"2";
        }
        return str + L" 2";
    }

    std::wstring prefix = str.substr(0, i + 1);
    std::wstring numStr = str.substr(i + 1);
    int padLength = (int)numStr.length();

    try {
        unsigned long long num = std::stoull(numStr);
        num++;
        std::wstring newNum = std::to_wstring(num);
        // Preserve zero padding if existing numStr had leading zero (e.g. 01 -> 02, 09 -> 10)
        if ((int)newNum.length() < padLength && numStr[0] == L'0') {
            newNum = std::wstring(padLength - newNum.length(), L'0') + newNum;
        }
        return prefix + newNum;
    } catch (...) {
        return str + L"_1";
    }
}

std::wstring IncrementCounter(const std::wstring& current) {
    return IncrementAutoname(current);
}

std::wstring GetClipboardTextSafe(HWND hwnd, size_t maxChars) {
    if (!OpenClipboard(hwnd)) {
        return L"";
    }

    HANDLE hData = GetClipboardData(CF_UNICODETEXT);
    if (!hData) {
        CloseClipboard();
        return L"";
    }

    const wchar_t* pText = static_cast<const wchar_t*>(GlobalLock(hData));
    if (!pText) {
        CloseClipboard();
        return L"";
    }

    size_t len = 0;
    while (len <= maxChars && pText[len] != L'\0') {
        len++;
    }

    std::wstring result;
    if (len <= maxChars) {
        result.assign(pText, len);
    }

    GlobalUnlock(hData);
    CloseClipboard();

    return result;
}

bool SetClipboardTextSafe(HWND hwnd, const std::wstring& text) {
    if (text.empty() || !OpenClipboard(hwnd)) {
        return false;
    }

    EmptyClipboard();
    size_t byteCount = (text.length() + 1) * sizeof(wchar_t);
    HGLOBAL hGlobal = GlobalAlloc(GMEM_MOVEABLE, byteCount);
    if (!hGlobal) {
        CloseClipboard();
        return false;
    }

    wchar_t* pDst = static_cast<wchar_t*>(GlobalLock(hGlobal));
    if (pDst) {
        wcscpy_s(pDst, text.length() + 1, text.c_str());
        GlobalUnlock(hGlobal);
        SetClipboardData(CF_UNICODETEXT, hGlobal);
    } else {
        GlobalFree(hGlobal);
    }

    CloseClipboard();
    return true;
}

std::vector<wchar_t> BuildChildEnvironmentBlock(const std::wstring& prependPath, const std::wstring& denoDir) {
    std::vector<wchar_t> result;
    LPWCH envStrings = GetEnvironmentStringsW();
    if (!envStrings) {
        return result;
    }

    std::vector<std::wstring> entries;
    bool foundPath = false;
    bool foundDeno = false;

    LPWCH ptr = envStrings;
    while (*ptr != L'\0') {
        std::wstring entry = ptr;
        ptr += entry.length() + 1;

        if (entry.empty()) continue;

        // Preserve internal drive-current-directory variables like "=C:=C:\dir"
        if (entry[0] == L'=') {
            entries.push_back(entry);
            continue;
        }

        size_t eqPos = entry.find(L'=');
        if (eqPos == std::wstring::npos) {
            entries.push_back(entry);
            continue;
        }

        std::wstring varName = entry.substr(0, eqPos);
        std::wstring varVal = entry.substr(eqPos + 1);

        if (_wcsicmp(varName.c_str(), L"PATH") == 0) {
            foundPath = true;
            std::wstring combinedPath;
            if (!prependPath.empty()) {
                combinedPath = prependPath;
                if (combinedPath.back() != L';') combinedPath += L';';
                combinedPath += varVal;
            } else {
                combinedPath = varVal;
            }
            entries.push_back(L"PATH=" + combinedPath);
        } else if (_wcsicmp(varName.c_str(), L"DENO_DIR") == 0) {
            foundDeno = true;
            if (!denoDir.empty()) {
                entries.push_back(L"DENO_DIR=" + denoDir);
            } else {
                entries.push_back(entry);
            }
        } else {
            entries.push_back(entry);
        }
    }

    FreeEnvironmentStringsW(envStrings);

    if (!foundPath && !prependPath.empty()) {
        entries.push_back(L"PATH=" + prependPath);
    }
    if (!foundDeno && !denoDir.empty()) {
        entries.push_back(L"DENO_DIR=" + denoDir);
    }

    // Ensure Python / yt-dlp strictly uses UTF-8 for stdio and subprocesses on Windows
    entries.push_back(L"PYTHONIOENCODING=utf-8");
    entries.push_back(L"PYTHONUTF8=1");

    // Sort entries case-insensitively (standard Windows requirement for environment blocks)
    std::sort(entries.begin(), entries.end(), [](const std::wstring& a, const std::wstring& b) {
        return _wcsicmp(a.c_str(), b.c_str()) < 0;
    });

    // Pack into contiguous null-delimited buffer ending with double null (\0\0)
    for (const auto& e : entries) {
        result.insert(result.end(), e.begin(), e.end());
        result.push_back(L'\0');
    }
    result.push_back(L'\0'); // Final terminating null

    return result;
}

std::wstring GetCurrentDateTimeString() {
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t buf[64];
    swprintf_s(buf, L"%04d-%02d-%02d %02d:%02d:%02d",
               st.wYear, st.wMonth, st.wDay,
               st.wHour, st.wMinute, st.wSecond);
    return std::wstring(buf);
}

std::wstring BrowseForFolder(HWND owner, const std::wstring& initialDir) {
    IFileDialog* pfd = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pfd));
    if (SUCCEEDED(hr)) {
        DWORD dwOptions;
        if (SUCCEEDED(pfd->GetOptions(&dwOptions))) {
            pfd->SetOptions(dwOptions | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
        }
        pfd->SetTitle(L"Select Download Folder");

        if (!initialDir.empty()) {
            IShellItem* psiFolder = nullptr;
            if (SUCCEEDED(SHCreateItemFromParsingName(initialDir.c_str(), NULL, IID_PPV_ARGS(&psiFolder)))) {
                pfd->SetFolder(psiFolder);
                psiFolder->Release();
            }
        }

        if (SUCCEEDED(pfd->Show(owner))) {
            IShellItem* psiResult = nullptr;
            if (SUCCEEDED(pfd->GetResult(&psiResult))) {
                PWSTR pszPath = nullptr;
                if (SUCCEEDED(psiResult->GetDisplayName(SIGDN_FILESYSPATH, &pszPath))) {
                    std::wstring selected(pszPath);
                    CoTaskMemFree(pszPath);
                    psiResult->Release();
                    pfd->Release();
                    return selected;
                }
                psiResult->Release();
            }
        }
        pfd->Release();
    }

    BROWSEINFOW bi;
    ZeroMemory(&bi, sizeof(bi));
    bi.hwndOwner = owner;
    bi.lpszTitle = L"Select Download Folder";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;

    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
    if (pidl) {
        wchar_t path[MAX_PATH] = { 0 };
        if (SHGetPathFromIDListW(pidl, path)) {
            CoTaskMemFree(pidl);
            return std::wstring(path);
        }
        CoTaskMemFree(pidl);
    }

    return L"";
}

std::wstring FormatFileSize(unsigned long long bytes) {
    const wchar_t* units[] = { L"B", L"KB", L"MB", L"GB", L"TB" };
    int unitIndex = 0;
    double size = (double)bytes;
    while (size >= 1024.0 && unitIndex < 4) {
        size /= 1024.0;
        unitIndex++;
    }
    wchar_t buf[32];
    swprintf_s(buf, L"%.2f %s", size, units[unitIndex]);
    return std::wstring(buf);
}

struct ComponentCandidate {
    std::wstring fullPath;
    int depth = 0;
    FILETIME lastWriteTime = { 0, 0 };
};

static void ScanDirectoryForComponent(const std::wstring& currentDir,
                                      const std::wstring& targetExe,
                                      int currentDepth,
                                      int maxDepth,
                                      std::vector<ComponentCandidate>& outCandidates) {
    if (currentDepth > maxDepth) return;

    // Check direct existence in currentDir
    std::wstring directFile = currentDir + L"\\" + targetExe;
    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (GetFileAttributesExW(directFile.c_str(), GetFileExInfoStandard, &fad)) {
        if (!(fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
            ComponentCandidate c;
            c.fullPath = directFile;
            c.depth = currentDepth;
            c.lastWriteTime = fad.ftLastWriteTime;
            outCandidates.push_back(c);
        }
    }

    if (currentDepth == maxDepth) return;

    // Scan subdirectories
    std::wstring searchPattern = currentDir + L"\\*";
    WIN32_FIND_DATAW fd;
    HANDLE hFind = FindFirstFileW(searchPattern.c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) return;

    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) {
                continue;
            }
            // Skip non-binary directories
            if (_wcsicmp(fd.cFileName, L"temp") == 0 ||
                _wcsicmp(fd.cFileName, L"downloads") == 0 ||
                _wcsicmp(fd.cFileName, L".git") == 0 ||
                _wcsicmp(fd.cFileName, L".gemini") == 0 ||
                _wcsicmp(fd.cFileName, L".system_generated") == 0 ||
                _wcsicmp(fd.cFileName, L"$RECYCLE.BIN") == 0) {
                continue;
            }

            std::wstring subDir = currentDir + L"\\" + fd.cFileName;
            ScanDirectoryForComponent(subDir, targetExe, currentDepth + 1, maxDepth, outCandidates);
        }
    } while (FindNextFileW(hFind, &fd));

    FindClose(hFind);
}

ResolvedComponent ResolveComponent(const std::wstring& appDir, const std::wstring& exeName) {
    ResolvedComponent res;
    res.name = exeName;

    // 1. Recursive scan inside appDir (up to 4 subfolder levels)
    std::vector<ComponentCandidate> candidates;
    ScanDirectoryForComponent(appDir, exeName, 0, 4, candidates);

    if (!candidates.empty()) {
        // Deterministic selection:
        // Priority 1: Shallowest directory depth wins (root folder depth 0 wins over subfolder depth 1)
        // Priority 2: Newer modification time wins for candidates at the same depth
        // Priority 3: Alphabetical path fallback
        std::sort(candidates.begin(), candidates.end(), [](const ComponentCandidate& a, const ComponentCandidate& b) {
            if (a.depth != b.depth) {
                return a.depth < b.depth;
            }
            LONG comp = CompareFileTime(&a.lastWriteTime, &b.lastWriteTime);
            if (comp != 0) {
                return comp > 0;
            }
            return a.fullPath < b.fullPath;
        });

        res.inProgramFolder = true;
        res.isSubfolder = (candidates[0].depth > 0);
        res.programPath = candidates[0].fullPath;
        res.candidateCount = (int)candidates.size();
    }

    // 2. Search in system PATH environment variable
    wchar_t envPath[32768] = { 0 };
    DWORD envLen = GetEnvironmentVariableW(L"PATH", envPath, 32768);
    if (envLen > 0 && envLen < 32768) {
        std::wstringstream ss(envPath);
        std::wstring dir;
        while (std::getline(ss, dir, L';')) {
            dir = Trim(dir);
            if (dir.empty()) continue;
            if (dir.front() == L'\"' && dir.back() == L'\"' && dir.length() >= 2) {
                dir = dir.substr(1, dir.length() - 2);
            }
            if (PathsEqual(dir, appDir)) continue;
            std::wstring candidate = dir + L"\\" + exeName;
            if (FileExists(candidate)) {
                res.inSystemPath = true;
                res.systemPath = candidate;
                break;
            }
        }
    }

    // Fallback search using system SearchPathW (excluding local program folder)
    if (!res.inSystemPath) {
        wchar_t buf[MAX_PATH] = { 0 };
        DWORD sLen = SearchPathW(NULL, exeName.c_str(), NULL, MAX_PATH, buf, NULL);
        if (sLen > 0 && sLen < MAX_PATH) {
            std::wstring sp(buf);
            if (FileExists(sp) && !PathsEqual(sp, res.programPath)) {
                res.inSystemPath = true;
                res.systemPath = sp;
            }
        }
    }

    // Resolution priority rule:
    // If both successful: first use selected file in program folder tree and ignore system PATH versions.
    // If only one successful: use it.
    // If neither: not found.
    if (res.inProgramFolder) {
        res.found = true;
        res.path = res.programPath;
        if (res.inSystemPath) {
            res.hasBoth = true;
        }
    } else if (res.inSystemPath) {
        res.found = true;
        res.path = res.systemPath;
    } else {
        res.found = false;
        res.path = L"";
    }

    if (res.found) {
        res.parentDir = GetParentDir(res.path);
    }

    return res;
}

bool CheckPrerequisites(const std::wstring& appDir, std::wstring& outMissing) {
    outMissing.clear();
    auto ytdlp = ResolveComponent(appDir, L"yt-dlp.exe");
    auto deno = ResolveComponent(appDir, L"deno.exe");
    auto ffmpeg = ResolveComponent(appDir, L"ffmpeg.exe");

    if (!ytdlp.found) {
        outMissing += L"• yt-dlp.exe (Core engine missing from program folder and system PATH)\n";
    }
    if (!deno.found) {
        outMissing += L"• deno.exe (JavaScript solver missing from program folder and system PATH)\n";
    }
    if (!ffmpeg.found) {
        outMissing += L"• ffmpeg.exe (Media muxer/encoder missing from program folder and system PATH)\n";
    }

    return (ytdlp.found && deno.found && ffmpeg.found);
}

std::wstring PathValidationResult::FormatReport() const {
    std::wstring report;
    report += L"Target: " + targetPath + L"\n";
    for (const auto& issue : issues) {
        if (issue.severity == PathIssueSeverity::Error) {
            report += L"  • [ERROR] ";
        } else {
            report += L"  • [WARNING] ";
        }
        report += issue.ruleName + L":\n";
        report += L"    " + issue.description + L"\n";
        report += L"    -> Fix: " + issue.suggestion + L"\n\n";
    }
    return report;
}

std::wstring AppEnvironmentHealth::FormatCombinedReport() const {
    std::wstring report;
    report += L"AVD detected potential Windows path or naming issues:\n\n";

    bool hasAny = false;
    auto appendSection = [&](const std::wstring& header, const PathValidationResult& res) {
        if (!res.issues.empty()) {
            hasAny = true;
            report += L"=== " + header + L" ===\n";
            report += res.FormatReport();
        }
    };

    appendSection(L"Application Executable", exeResult);
    appendSection(L"Application Directory", appDirResult);
    appendSection(L"Download Save Folder", downloadFolderResult);

    if (!hasAny) {
        report += L"No path or naming issues detected. All locations are healthy.\n";
    } else {
        report += L"Note: AVD will not modify your paths automatically. Please resolve the above issues manually to prevent crashes or file access errors.\n";
    }

    return report;
}

PathValidationResult InspectPathForWindowsBugs(const std::wstring& path, bool isDirectory) {
    PathValidationResult res;
    res.targetPath = path;
    res.isDirectory = isDirectory;

    if (path.empty()) {
        res.issues.push_back({
            PathIssueSeverity::Error,
            L"Empty Path",
            L"The path string is completely empty.",
            L"Provide a valid file or folder path."
        });
        return res;
    }

    // 1. MAX_PATH Limit (260 characters)
    size_t totalLen = path.length();
    if (isDirectory) {
        if (totalLen >= 240) {
            res.issues.push_back({
                PathIssueSeverity::Error,
                L"MAX_PATH (Path Too Long)",
                L"Directory path is " + std::to_wstring(totalLen) + L" characters long (exceeds safe directory limit of 240). When downloading videos or writing files, full paths will exceed the 260-character Windows limit (MAX_PATH), causing downloads to fail with 'File not found' or crash.",
                L"Move the folder to a shorter path closer to the drive root (such as C:\\AVD or C:\\Downloads)."
            });
        } else if (totalLen >= 180) {
            res.issues.push_back({
                PathIssueSeverity::Warning,
                L"MAX_PATH (Approaching Limit)",
                L"Directory path is " + std::to_wstring(totalLen) + L" characters long (approaching Windows 260-character limit). Long video titles or subfolders may exceed MAX_PATH.",
                L"Consider moving the folder to a shorter path closer to the drive root."
            });
        }
    } else {
        if (totalLen >= 256) {
            res.issues.push_back({
                PathIssueSeverity::Error,
                L"MAX_PATH (Executable Path Too Long)",
                L"Executable path is " + std::to_wstring(totalLen) + L" characters long (exceeds safe MAX_PATH limit).",
                L"Move the application folder to a shorter path closer to the drive root."
            });
        } else if (totalLen >= 200) {
            res.issues.push_back({
                PathIssueSeverity::Warning,
                L"MAX_PATH (Approaching Limit)",
                L"Executable path is " + std::to_wstring(totalLen) + L" characters long.",
                L"Consider moving the application to a shorter path closer to the drive root."
            });
        }
    }

    // 2. Character Encoding / Non-ASCII Symbols
    bool hasNonAscii = false;
    for (wchar_t ch : path) {
        if (static_cast<unsigned int>(ch) > 127) {
            hasNonAscii = true;
            break;
        }
    }
    if (hasNonAscii) {
        res.issues.push_back({
            PathIssueSeverity::Warning,
            L"Non-ASCII / Multi-byte Characters",
            L"Path contains non-ASCII characters (e.g. Cyrillic, CJK, accents, or special language symbols). External tools (ffmpeg, deno, Python runtimes) or systems without global UTF-8 enabled may fail to read, write, or launch processes in this directory.",
            L"If you encounter download or merge errors, move AVD and your Downloads folder to a path using only standard English ASCII characters (e.g. C:\\AVD), or enable 'Beta: Use Unicode UTF-8 for worldwide language support' in Windows Region settings."
        });
    }

    // 3. Illegal Windows Characters (< > " | ? * and control chars < 32 and invalid colons)
    std::wstring illegalFound;
    bool hasIllegal = false;
    for (size_t i = 0; i < path.length(); ++i) {
        wchar_t ch = path[i];
        if (ch < 32) {
            hasIllegal = true;
            if (illegalFound.find(L"[Ctrl]") == std::wstring::npos) {
                illegalFound += L"[ControlChars] ";
            }
        } else if (ch == L'<' || ch == L'>' || ch == L'\"' || ch == L'|' || ch == L'?' || ch == L'*') {
            hasIllegal = true;
            if (illegalFound.find(ch) == std::wstring::npos) {
                illegalFound += ch;
                illegalFound += L' ';
            }
        } else if (ch == L':') {
            bool validDriveColon = (i == 1 && iswalpha(path[0]));
            bool validExtendedColon = (path.rfind(L"\\\\?\\", 0) == 0 && i == 5 && iswalpha(path[4]));
            if (!validDriveColon && !validExtendedColon) {
                hasIllegal = true;
                if (illegalFound.find(L':') == std::wstring::npos) {
                    illegalFound += L": ";
                }
            }
        }
    }
    if (hasIllegal) {
        res.issues.push_back({
            PathIssueSeverity::Error,
            L"Illegal Characters",
            L"Path contains character(s) forbidden by Windows file systems: " + illegalFound,
            L"Rename the folder or file to remove all illegal characters (< > : \" | ? *)."
        });
    }

    // 4. Shell Escape Hazard Characters (%)
    if (path.find(L'%') != std::wstring::npos) {
        res.issues.push_back({
            PathIssueSeverity::Warning,
            L"Shell / Template Hazard ('%')",
            L"Path contains the '%' character. yt-dlp uses '%' for output template syntax, and Windows cmd uses it for variable expansion. Having '%' in folder paths can corrupt filenames or cause downloads to fail.",
            L"Rename the folder to remove '%' (for example, replace '%20' with standard text or spaces)."
        });
    }

    // 5. Shell Special Characters (^, &, !)
    std::wstring shellChars;
    for (wchar_t ch : path) {
        if (ch == L'^' || ch == L'&' || ch == L'!') {
            if (shellChars.find(ch) == std::wstring::npos) {
                shellChars += ch;
                shellChars += L' ';
            }
        }
    }
    if (!shellChars.empty()) {
        res.issues.push_back({
            PathIssueSeverity::Warning,
            L"Shell Special Characters",
            L"Path contains shell special characters (" + shellChars + L"). These can cause command-line argument parsing errors when invoking child processes.",
            L"Rename the folder to avoid shell special characters (^, &, !)."
        });
    }

    // 6. Path Segments Analysis (Trailing space, trailing dot, leading space, reserved DOS device names)
    std::wstring pToSplit = path;
    if (pToSplit.rfind(L"\\\\?\\", 0) == 0) {
        pToSplit = pToSplit.substr(4);
    }

    static const wchar_t* RESERVED_DOS_NAMES[] = {
        L"CON", L"PRN", L"AUX", L"NUL",
        L"COM1", L"COM2", L"COM3", L"COM4", L"COM5", L"COM6", L"COM7", L"COM8", L"COM9",
        L"LPT1", L"LPT2", L"LPT3", L"LPT4", L"LPT5", L"LPT6", L"LPT7", L"LPT8", L"LPT9"
    };

    size_t startIdx = 0;
    while (startIdx < pToSplit.length()) {
        size_t endIdx = pToSplit.find_first_of(L"\\/", startIdx);
        if (endIdx == std::wstring::npos) endIdx = pToSplit.length();

        std::wstring seg = pToSplit.substr(startIdx, endIdx - startIdx);
        startIdx = endIdx + 1;

        if (seg.empty()) continue;

        // Drive specifier like "C:" is not a standard segment
        if (seg.length() == 2 && iswalpha(seg[0]) && seg[1] == L':') continue;

        // Current/parent directory tokens
        if (seg == L"." || seg == L"..") continue;

        // Trailing space
        if (seg.back() == L' ') {
            res.issues.push_back({
                PathIssueSeverity::Error,
                L"Trailing Space",
                L"Path segment '" + seg + L"' ends with a trailing space. The Windows API automatically strips trailing spaces, making the folder or file inaccessible to standard APIs and causing child processes (yt-dlp, ffmpeg) to crash or fail with 'File not found'.",
                L"Rename the folder or file in Windows Explorer or Command Prompt to remove the trailing space."
            });
        }

        // Trailing period
        if (seg.back() == L'.') {
            res.issues.push_back({
                PathIssueSeverity::Error,
                L"Trailing Period",
                L"Path segment '" + seg + L"' ends with a trailing period. The Windows API automatically strips trailing periods, causing file access errors and crashes in child processes.",
                L"Rename the folder or file in Windows Explorer or Command Prompt to remove the trailing period."
            });
        }

        // Leading space
        if (seg.front() == L' ') {
            res.issues.push_back({
                PathIssueSeverity::Warning,
                L"Leading Space",
                L"Path segment '" + seg + L"' begins with a space. This can cause argument parsing errors with command-line tools.",
                L"Rename the folder or file to remove the leading space."
            });
        }

        // Reserved DOS device names
        size_t firstDot = seg.find_first_of(L'.');
        std::wstring baseName = (firstDot != std::wstring::npos) ? seg.substr(0, firstDot) : seg;
        std::wstring baseUpper = baseName;
        for (wchar_t& c : baseUpper) c = towupper(c);

        bool isReserved = false;
        for (const wchar_t* resName : RESERVED_DOS_NAMES) {
            if (baseUpper == resName) {
                isReserved = true;
                break;
            }
        }
        if (isReserved) {
            res.issues.push_back({
                PathIssueSeverity::Error,
                L"Reserved DOS Device Name",
                L"Path segment '" + seg + L"' uses the reserved Windows device name '" + baseUpper + L"'. Windows restricts legacy DOS device names (CON, PRN, AUX, NUL, COM1-9, LPT1-9) regardless of file extension. Windows Explorer and system tools cannot reliably open, copy, or delete files in this folder.",
                L"Rename '" + seg + L"' to a different name (such as 'my_" + baseUpper + L"' or 'avd_folder')."
            });
        }
    }

    // 7. Executable Specific Checks
    if (!isDirectory) {
        size_t slash = path.find_last_of(L"\\/");
        std::wstring filename = (slash != std::wstring::npos) ? path.substr(slash + 1) : path;

        if (filename.length() < 4) {
            res.issues.push_back({
                PathIssueSeverity::Error,
                L"Executable Extension",
                L"Executable file name '" + filename + L"' does not have a valid .exe extension.",
                L"Rename the executable file to end with .exe."
            });
        } else {
            std::wstring ext = filename.substr(filename.length() - 4);
            for (wchar_t& c : ext) c = towlower(c);
            if (ext != L".exe") {
                res.issues.push_back({
                    PathIssueSeverity::Error,
                    L"Executable Extension",
                    L"Executable file name '" + filename + L"' does not end with .exe.",
                    L"Rename the executable file to end with .exe."
                });
            } else {
                std::wstring baseWithoutExt = filename.substr(0, filename.length() - 4);
                if (!baseWithoutExt.empty() && baseWithoutExt.back() == L'.') {
                    res.issues.push_back({
                        PathIssueSeverity::Error,
                        L"Malformed Executable Name (Double Dot)",
                        L"Executable file name '" + filename + L"' has double dots before the extension ('..exe'). This can trigger Windows security warnings or execution failures.",
                        L"Rename the executable file to 'AVD.exe'."
                    });
                }
                if (!baseWithoutExt.empty() && baseWithoutExt.back() == L' ') {
                    res.issues.push_back({
                        PathIssueSeverity::Error,
                        L"Malformed Executable Name (Trailing Space)",
                        L"Executable file name '" + filename + L"' has a space before the .exe extension. Windows strips trailing spaces, leading to process launch failures.",
                        L"Rename the executable file to remove the space before .exe (e.g. 'AVD.exe')."
                    });
                }
            }
        }
    }

    return res;
}

AppEnvironmentHealth ValidateAppEnvironment(const std::wstring& downloadFolder) {
    AppEnvironmentHealth health;

    wchar_t exeBuffer[MAX_PATH] = { 0 };
    DWORD len = GetModuleFileNameW(NULL, exeBuffer, MAX_PATH);
    std::wstring exePath = (len > 0) ? std::wstring(exeBuffer) : L"";

    std::wstring appDir = GetAppDir();

    if (!exePath.empty()) {
        health.exeResult = InspectPathForWindowsBugs(exePath, false);
    }
    if (!appDir.empty()) {
        health.appDirResult = InspectPathForWindowsBugs(appDir, true);
    }
    if (!downloadFolder.empty()) {
        health.downloadFolderResult = InspectPathForWindowsBugs(downloadFolder, true);
    }

    return health;
}

} // namespace Utils
