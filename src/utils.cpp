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

std::wstring GetCurrentExePath() {
    std::vector<wchar_t> buf(MAX_PATH, L'\0');
    while (true) {
        DWORD len = GetModuleFileNameW(NULL, buf.data(), (DWORD)buf.size());
        if (len == 0) return L"";
        if (len < buf.size() - 1) {
            return std::wstring(buf.data(), len);
        }
        if (buf.size() >= 32768) return L"";
        buf.resize(buf.size() * 2, L'\0');
    }
}

std::wstring GetAppDir() {
    std::wstring exe = GetCurrentExePath();
    if (exe.empty()) return L"";
    size_t slash = exe.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return L"";
    return exe.substr(0, slash);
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

void DeleteDirectoryRecursive(const std::wstring& dirPath) {
    if (dirPath.empty() || dirPath.length() <= 3 || !DirectoryExists(dirPath)) return;

    std::wstring cleanDir = dirPath;
    while (cleanDir.length() > 3 && (cleanDir.back() == L'\\' || cleanDir.back() == L'/')) {
        cleanDir.pop_back();
    }
    if (cleanDir.length() <= 3) return;

    std::wstring searchPattern = cleanDir + L"\\*";
    WIN32_FIND_DATAW fd;
    HANDLE hFind = FindFirstFileW(searchPattern.c_str(), &fd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) {
                continue;
            }
            std::wstring entryPath = cleanDir + L"\\" + fd.cFileName;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                // Never follow directory symlinks/junctions when recursively deleting
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
                    RemoveDirectoryW(entryPath.c_str());
                } else {
                    DeleteDirectoryRecursive(entryPath);
                }
            } else {
                SetFileAttributesW(entryPath.c_str(), FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(entryPath.c_str());
            }
        } while (FindNextFileW(hFind, &fd));
        FindClose(hFind);
    }
    SetFileAttributesW(cleanDir.c_str(), FILE_ATTRIBUTE_NORMAL);
    RemoveDirectoryW(cleanDir.c_str());
}

bool IsPathInsideDirectory(const std::wstring& childPath, const std::wstring& parentDir) {
    std::wstring c = NormalizePath(childPath);
    std::wstring p = NormalizePath(parentDir);
    if (c.empty() || p.empty()) return false;
    while (p.length() > 3 && p.back() == L'\\') p.pop_back();
    while (c.length() > 3 && c.back() == L'\\') c.pop_back();

    if (c.length() <= p.length()) return false;
    if (_wcsnicmp(c.c_str(), p.c_str(), p.length()) != 0) return false;
    if (p.back() == L'\\') return true;
    return (c[p.length()] == L'\\');
}

bool ValidatePEExecutable(const std::wstring& filePath, bool requireX64) {
    HANDLE hFile = CreateFileW(filePath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE) return false;

    LARGE_INTEGER fsize = { 0 };
    if (!GetFileSizeEx(hFile, &fsize) || fsize.QuadPart < 1024) {
        CloseHandle(hFile);
        return false;
    }

    BYTE dosHeader[64] = { 0 };
    DWORD bytesRead = 0;
    if (!ReadFile(hFile, dosHeader, sizeof(dosHeader), &bytesRead, NULL) || bytesRead < sizeof(dosHeader)) {
        CloseHandle(hFile);
        return false;
    }
    if (dosHeader[0] != 'M' || dosHeader[1] != 'Z') {
        CloseHandle(hFile);
        return false;
    }

    DWORD peOffset = 0;
    memcpy(&peOffset, dosHeader + 60, sizeof(DWORD));
    if (peOffset < 64 || (LONGLONG)peOffset + 24 > fsize.QuadPart) {
        CloseHandle(hFile);
        return false;
    }

    LARGE_INTEGER seekPos;
    seekPos.QuadPart = (LONGLONG)peOffset;
    if (!SetFilePointerEx(hFile, seekPos, NULL, FILE_BEGIN)) {
        CloseHandle(hFile);
        return false;
    }

    BYTE peSigAndCoff[6] = { 0 };
    if (!ReadFile(hFile, peSigAndCoff, sizeof(peSigAndCoff), &bytesRead, NULL) || bytesRead < sizeof(peSigAndCoff)) {
        CloseHandle(hFile);
        return false;
    }
    CloseHandle(hFile);

    if (peSigAndCoff[0] != 'P' || peSigAndCoff[1] != 'E' || peSigAndCoff[2] != 0 || peSigAndCoff[3] != 0) {
        return false;
    }

    WORD machine = 0;
    memcpy(&machine, peSigAndCoff + 4, sizeof(WORD));
    if (requireX64) {
        return (machine == IMAGE_FILE_MACHINE_AMD64);
    }
    return (machine == IMAGE_FILE_MACHINE_AMD64 || machine == IMAGE_FILE_MACHINE_I386 || machine == IMAGE_FILE_MACHINE_ARM64);
}

bool ValidateZipFile(const std::wstring& filePath) {
    HANDLE hFile = CreateFileW(filePath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE) return false;

    LARGE_INTEGER fsize = { 0 };
    if (!GetFileSizeEx(hFile, &fsize) || fsize.QuadPart < 22) {
        CloseHandle(hFile);
        return false;
    }

    BYTE sig[4] = { 0 };
    DWORD bytesRead = 0;
    bool ok = ReadFile(hFile, sig, 4, &bytesRead, NULL) && bytesRead == 4 &&
              sig[0] == 'P' && sig[1] == 'K' &&
              ((sig[2] == 0x03 && sig[3] == 0x04) || (sig[2] == 0x05 && sig[3] == 0x06));
    CloseHandle(hFile);
    return ok;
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

std::wstring EnsureFileExtension(const std::wstring& filename, const std::wstring& ext) {
    if (ext.empty()) return filename;
    std::wstring normExt = (ext[0] == L'.') ? ext : (L"." + ext);
    if (filename.length() >= normExt.length() &&
        _wcsicmp(filename.c_str() + filename.length() - normExt.length(), normExt.c_str()) == 0) {
        return filename;
    }
    std::wstring base = filename;
    while (!base.empty() && (base.back() == L'.' || base.back() == L' ')) {
        base.pop_back();
    }
    if (base.empty()) base = L"video";
    return base + normExt;
}

std::wstring StripFileExtension(const std::wstring& filename, const std::wstring& ext) {
    if (ext.empty()) return filename;
    std::wstring normExt = (ext[0] == L'.') ? ext : (L"." + ext);
    if (filename.length() >= normExt.length() &&
        _wcsicmp(filename.c_str() + filename.length() - normExt.length(), normExt.c_str()) == 0) {
        return filename.substr(0, filename.length() - normExt.length());
    }
    return filename;
}

bool IsKnownMediaExtension(const std::wstring& ext) {
    if (ext.empty()) return false;
    std::wstring norm = (ext[0] == L'.') ? ext : (L"." + ext);
    static const wchar_t* KNOWN_EXTS[] = {
        L".mp4", L".mkv", L".webm", L".mov", L".avi", L".flv", L".ts", L".m4v",
        L".wmv", L".mpg", L".mpeg", L".3gp", L".ogv",
        L".mp3", L".m4a", L".aac", L".opus", L".ogg", L".wav", L".flac", L".alac", L".wma"
    };
    for (const wchar_t* k : KNOWN_EXTS) {
        if (_wcsicmp(norm.c_str(), k) == 0) return true;
    }
    return false;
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

std::wstring BrowseForFile(HWND owner, const wchar_t* filter, const std::wstring& title) {
    wchar_t szFile[MAX_PATH] = { 0 };
    OPENFILENAMEW ofn = { 0 };
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = filter;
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

    auto getAuthorityEnd = [](const std::wstring& s) -> size_t {
        size_t schemePos = s.find(L"://");
        size_t hostStart = (schemePos != std::wstring::npos) ? (schemePos + 3) : 0;
        size_t pathStart = s.find_first_of(L"/?#", hostStart);
        return (pathStart != std::wstring::npos) ? pathStart : s.length();
    };
    size_t authEnd1 = getAuthorityEnd(s1);
    size_t authEnd2 = getAuthorityEnd(s2);
    if (authEnd1 != authEnd2) return false;

    for (size_t i = 0; i < s1.length(); ++i) {
        if (i < authEnd1) {
            if (towlower(s1[i]) != towlower(s2[i])) return false;
        } else {
            if (s1[i] != s2[i]) return false;
        }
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

    // Preserve standard Windows filename symbols (spaces, _ . ' - ( ) [ ] , @ & + = ! # $ % ^ ~ ; { }, Unicode).
    // Only normalize ASCII double quotes '"' -> '\'' (NTFS forbids '"'), replace OS-illegal < > : / \ | ? * with '_',
    // convert tab/newline whitespace controls into spaces, and strip other control chars (< 32).
    bool lastWasIllegalUnder = false;
    for (wchar_t ch : trimmed) {
        if (ch == L'\t' || ch == L'\r' || ch == L'\n') {
            result.push_back(L' ');
            lastWasIllegalUnder = false;
        } else if (ch < 32) {
            lastWasIllegalUnder = false;
        } else if (ch == L'\"') {
            result.push_back(L'\'');
            lastWasIllegalUnder = false;
        } else if (ch == L'<' || ch == L'>' || ch == L':' ||
                   ch == L'/' || ch == L'\\' || ch == L'|' ||
                   ch == L'?' || ch == L'*') {
            if (!lastWasIllegalUnder && (result.empty() || result.back() != L'_')) {
                result.push_back(L'_');
            }
            lastWasIllegalUnder = true;
        } else {
            result.push_back(ch);
            lastWasIllegalUnder = false;
        }
    }

    // Collapse runs of consecutive spaces into a single space while preserving intentional underscores
    std::wstring collapsed;
    collapsed.reserve(result.length());
    bool prevSpace = false;
    for (wchar_t ch : result) {
        if (ch == L' ') {
            if (!prevSpace) {
                collapsed.push_back(ch);
                prevSpace = true;
            }
        } else {
            collapsed.push_back(ch);
            prevSpace = false;
        }
    }
    result = collapsed;

    // Strip leading/trailing spaces and dots (Windows Win32 API strips trailing dots/spaces)
    size_t start = result.find_first_not_of(L" .");
    if (start == std::wstring::npos) return L"video1";
    size_t end = result.find_last_not_of(L" .");
    result = result.substr(start, end - start + 1);

    // If all characters were stripped or replaced solely by illegal-char underscores/dots/spaces
    if (result.find_first_not_of(L"._ ") == std::wstring::npos) {
        return L"video1";
    }

    // Enforce max safe stem length (150 chars) to prevent MAX_PATH overflows
    if (result.length() > 150) {
        result = result.substr(0, 150);
        while (!result.empty() && (result.back() == L'.' || result.back() == L' ')) {
            result.pop_back();
        }
    }

    if (result.empty() || result.find_first_not_of(L"._ ") == std::wstring::npos) {
        return L"video1";
    }

    // Check Windows reserved DOS device names (applies to stem before the first dot, case-insensitive)
    size_t firstDot = result.find_first_of(L'.');
    std::wstring basePart = Trim((firstDot != std::wstring::npos) ? result.substr(0, firstDot) : result);
    std::wstring upper = basePart;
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

    size_t pathStartIdx = 0;
    if (lowerU.rfind(L"http://", 0) == 0 || lowerU.rfind(L"https://", 0) == 0) {
        // segments[0] is scheme ("http:"/"https:") and segments[1] is host; never use host/scheme as filename
        pathStartIdx = 2;
    }
    if (segments.size() <= pathStartIdx) return L"";

    auto StripSegmentDirectivesAndExt = [](std::wstring seg) -> std::wstring {
        // Strip HLS/DASH colon directives like ":hls:manifest.m3u8"
        size_t colonPos = seg.find(L':');
        if (colonPos != std::wstring::npos) {
            std::wstring preColon = seg.substr(0, colonPos);
            if (!preColon.empty()) {
                seg = preColon;
            }
        }
        // Strip common media extensions so generic checks inspect the stem cleanly
        const wchar_t* exts[] = {
            L".mp4", L".m3u8", L".mpd", L".webm", L".mkv", L".ts", L".m4v", L".flv", L".avi", L".mov",
            L".mp3", L".m4a", L".aac", L".ogg", L".wav", L".flac"
        };
        for (const wchar_t* e : exts) {
            size_t elen = wcslen(e);
            if (seg.length() > elen) {
                std::wstring tail = seg.substr(seg.length() - elen);
                for (auto& c : tail) c = towlower(c);
                if (tail == e) {
                    seg = seg.substr(0, seg.length() - elen);
                    break;
                }
            }
        }
        return seg;
    };

    auto IsGenericStreamSegment = [](const std::wstring& stem) -> bool {
        if (stem.empty()) return true;
        std::wstring low = stem;
        for (auto& c : low) c = towlower(c);

        const wchar_t* exactGeneric[] = {
            L"video", L"videos", L"audio", L"media", L"clip", L"clips",
            L"watch", L"play", L"player", L"embed", L"download", L"downloads",
            L"file", L"files", L"movie", L"movies", L"out", L"output",
            L"src", L"source", L"raw", L"orig", L"original", L"default",
            L"main", L"feed", L"track", L"stream", L"streams",
            L"hls", L"dash", L"prog_index", L"bipbop", L"v", L"a",
            L"hd", L"sd", L"ld", L"fhd", L"uhd", L"qhd", L"hdr", L"sdr",
            L"high", L"medium", L"med", L"low", L"best", L"worst", L"auto",
            L"2k", L"4k", L"8k", L"h264", L"h265", L"hevc", L"avc", L"avc1",
            L"vp9", L"av1", L"aac", L"mp3", L"mp4", L"webm", L"m4a"
        };
        for (const wchar_t* g : exactGeneric) {
            if (low == g) return true;
        }

        const wchar_t* genericPrefixes[] = {
            L"manifest", L"master", L"index", L"playlist", L"chunklist", L"chunk", L"segment", L"frag", L"init"
        };
        for (const wchar_t* p : genericPrefixes) {
            if (low.rfind(p, 0) == 0) return true;
        }

        auto isDigitsOnly = [](const std::wstring& s) -> bool {
            if (s.empty()) return false;
            for (wchar_t ch : s) {
                if (!iswdigit(ch)) return false;
            }
            return true;
        };
        if (low.size() >= 2 && low.back() == L'p' && isDigitsOnly(low.substr(0, low.size() - 1))) return true;
        if (low.size() >= 2 && low.back() == L'k' && isDigitsOnly(low.substr(0, low.size() - 1))) return true;
        if (low.size() >= 5 && low.rfind(L"kbps") == low.size() - 4 && isDigitsOnly(low.substr(0, low.size() - 4))) return true;
        size_t xPos = low.find(L'x');
        if (xPos != std::wstring::npos && isDigitsOnly(low.substr(0, xPos)) && isDigitsOnly(low.substr(xPos + 1))) return true;

        return false;
    };

    auto IsBareHexToken = [](const std::wstring& s) -> bool {
        if (s.length() < 32) return false;
        for (wchar_t c : s) {
            if (!iswxdigit(c) && c != L'-' && c != L'_') return false;
        }
        return true;
    };

    for (int i = (int)segments.size() - 1; i >= (int)pathStartIdx; --i) {
        std::wstring stem = StripSegmentDirectivesAndExt(segments[i]);
        if (IsGenericStreamSegment(stem)) continue;

        std::wstring safe = SanitizeFilename(stem);
        if (safe.empty() || (safe == L"video1" && stem != L"video1")) continue;
        if (IsGenericStreamSegment(safe)) continue;
        if (IsBareHexToken(safe)) continue;

        return safe;
    }

    return L"";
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
    bool ok = false;
    if (pDst) {
        wcscpy_s(pDst, text.length() + 1, text.c_str());
        GlobalUnlock(hGlobal);
        if (SetClipboardData(CF_UNICODETEXT, hGlobal) != NULL) {
            ok = true;
        } else {
            GlobalFree(hGlobal);
        }
    } else {
        GlobalFree(hGlobal);
    }

    CloseClipboard();
    return ok;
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

    // 2. Search in system PATH environment variable (heap-allocated to avoid large stack buffers)
    DWORD envNeed = GetEnvironmentVariableW(L"PATH", NULL, 0);
    std::vector<wchar_t> envPathBuf;
    DWORD envLen = 0;
    if (envNeed > 0 && envNeed <= 65536) {
        envPathBuf.resize(envNeed + 1, L'\0');
        envLen = GetEnvironmentVariableW(L"PATH", envPathBuf.data(), (DWORD)envPathBuf.size());
    }
    if (envLen > 0 && envLen < envPathBuf.size()) {
        std::wstringstream ss(envPathBuf.data());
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

    // Fallback search strictly within system PATH directories (never leak arbitrary CWD when PATH is empty)
    if (!res.inSystemPath && envLen > 0 && envLen < envPathBuf.size()) {
        wchar_t buf[MAX_PATH] = { 0 };
        DWORD sLen = SearchPathW(envPathBuf.data(), exeName.c_str(), NULL, MAX_PATH, buf, NULL);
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

    // 2. Illegal Windows Characters (< > " | ? * and control chars < 32 and invalid colons)
    // Note: Ordinary NTFS-valid characters (spaces, _, ., ', -, (), [], &, !, %, ^, leading spaces, and Unicode)
    // are allowed safely because AVD launches processes directly via CreateProcessW with CREATE_UNICODE_ENVIRONMENT.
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

    // 3. Path Segments Analysis (Trailing space, trailing dot, reserved DOS device names)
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
