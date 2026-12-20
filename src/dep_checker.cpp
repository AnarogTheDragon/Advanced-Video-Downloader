#define UNICODE
#define _UNICODE

#include "dep_checker.h"
#include "utils.h"
#include "../res/resource.h"
#include <winhttp.h>
#include <thread>
#include <sstream>
#include <algorithm>
#include <cwctype>

static std::vector<int> ParseSemverNumbers(const std::wstring& verStr) {
    std::vector<int> nums;
    std::wstring clean;
    for (wchar_t c : verStr) {
        if (iswdigit(c) || c == L'.') {
            clean += c;
        }
    }
    std::wstringstream ss(clean);
    std::wstring token;
    while (std::getline(ss, token, L'.')) {
        if (!token.empty()) {
            try {
                nums.push_back(std::stoi(token));
            } catch (...) {
                nums.push_back(0);
            }
        }
    }
    while (nums.size() < 3) nums.push_back(0);
    return nums;
}

static int CompareSemver(const std::wstring& v1, const std::wstring& v2) {
    auto n1 = ParseSemverNumbers(v1);
    auto n2 = ParseSemverNumbers(v2);
    for (size_t i = 0; i < std::max(n1.size(), n2.size()); ++i) {
        int a = (i < n1.size()) ? n1[i] : 0;
        int b = (i < n2.size()) ? n2[i] : 0;
        if (a < b) return -1;
        if (a > b) return 1;
    }
    return 0;
}

static int CompareDateVersion(const std::wstring& v1, const std::wstring& v2) {
    // Both expected format: YYYY.MM.DD
    auto n1 = ParseSemverNumbers(v1);
    auto n2 = ParseSemverNumbers(v2);
    for (size_t i = 0; i < std::max(n1.size(), n2.size()); ++i) {
        int a = (i < n1.size()) ? n1[i] : 0;
        int b = (i < n2.size()) ? n2[i] : 0;
        if (a < b) return -1;
        if (a > b) return 1;
    }
    return 0;
}

void DepItem::AppendLog(const std::wstring& line) {
    if (line.empty()) return;

    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t ts[32];
    swprintf_s(ts, L"[%02d:%02d:%02d] ", st.wHour, st.wMinute, st.wSecond);

    if (line == lastLogMessage && repeatCount > 0 && lastLineOffset < logOutput.size()) {
        repeatCount++;
        // Rewind to start of last line and update with repeated count
        logOutput.resize(lastLineOffset);
        logOutput += ts;
        logOutput += line;
        logOutput += L" (repeated " + std::to_wstring(repeatCount) + L" times)\r\n";
    } else {
        lastLogMessage = line;
        repeatCount = 1;
        lastLineOffset = logOutput.size();
        logOutput += ts;
        logOutput += line;
        logOutput += L"\r\n";
    }

    // Strict bounded buffer: cap at 12288 characters (~12 KB) to prevent memory leaks/overfill
    constexpr size_t MAX_LOG_SIZE = 12288;
    constexpr size_t TARGET_LOG_SIZE = 8192;
    if (logOutput.size() > MAX_LOG_SIZE) {
        size_t excess = logOutput.size() - TARGET_LOG_SIZE;
        size_t nextLine = logOutput.find(L"\r\n", excess);
        if (nextLine != std::wstring::npos) {
            std::wstring trimmed = L"[... older log entries archived to conserve memory ...]\r\n";
            trimmed += logOutput.substr(nextLine + 2);
            logOutput = std::move(trimmed);
            size_t rfindPos = logOutput.rfind(L"\r\n", logOutput.size() > 2 ? logOutput.size() - 3 : 0);
            if (rfindPos == std::wstring::npos) lastLineOffset = 0;
            else lastLineOffset = rfindPos + 2;
        } else {
            logOutput = logOutput.substr(logOutput.size() - TARGET_LOG_SIZE);
            lastLineOffset = 0;
        }
    }
}

DepChecker::DepChecker() {
    m_avd.id = L"avd";
    m_avd.name = L"AVD";
    m_avd.description = L"AVD desktop application";
    m_avd.localVersion = AVD_VERSION_WSTR;
    m_avd.state = DepState::Latest;
    m_avd.badgeText = L"AVD: v" AVD_VERSION_WSTR;

    m_ytDlp.id = L"ytdlp";
    m_ytDlp.name = L"yt-dlp";
    m_ytDlp.description = L"Core video/audio extraction engine";
    m_ytDlp.badgeText = L"yt-dlp: checking...";

    m_deno.id = L"deno";
    m_deno.name = L"Deno";
    m_deno.description = L"JavaScript engine solving YouTube anti-bot n-sig challenges";
    m_deno.badgeText = L"Deno: checking...";

    m_ffmpeg.id = L"ffmpeg";
    m_ffmpeg.name = L"FFmpeg";
    m_ffmpeg.description = L"Stream muxer and MP3 audio converter";
    m_ffmpeg.badgeText = L"FFmpeg: checking...";
}

DepChecker::~DepChecker() {
}

void DepChecker::Init(HWND hNotifyWnd, UINT notifyMsg, const std::wstring& appDir) {
    m_hNotifyWnd = hNotifyWnd;
    m_notifyMsg = notifyMsg;
    m_appDir = appDir;
}

DepItem DepChecker::GetAvd() {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_avd;
}

DepItem DepChecker::GetYtDlp() {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_ytDlp;
}

DepItem DepChecker::GetDeno() {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_deno;
}

DepItem DepChecker::GetFFmpeg() {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_ffmpeg;
}

std::wstring DepChecker::RunProcessGetOutput(const std::wstring& exePath, const std::wstring& args, DWORD timeoutMs, bool firstLineOnly, int* pExitCode, const std::wstring& appDir) {
    if (!Utils::FileExists(exePath)) {
        if (pExitCode) *pExitCode = -1;
        return L"";
    }

    SECURITY_ATTRIBUTES sa = { sizeof(sa) };
    sa.bInheritHandle = TRUE;
    sa.lpSecurityDescriptor = NULL;

    HANDLE hReadPipe = NULL;
    HANDLE hWritePipe = NULL;
    if (!CreatePipe(&hReadPipe, &hWritePipe, &sa, 0)) {
        if (pExitCode) *pExitCode = -1;
        return L"";
    }
    SetHandleInformation(hReadPipe, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si = { sizeof(si) };
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.hStdOutput = hWritePipe;
    si.hStdError = hWritePipe;
    si.wShowWindow = SW_HIDE;

    PROCESS_INFORMATION pi = { 0 };

    std::wstring cmd = L"\"" + exePath + L"\" " + args;
    std::vector<wchar_t> cmdBuf(cmd.begin(), cmd.end());
    cmdBuf.push_back(L'\0');

    std::wstring effectiveDir = appDir.empty() ? Utils::GetAppDir() : appDir;
    std::vector<wchar_t> envBlock = Utils::BuildChildEnvironmentBlock(effectiveDir, effectiveDir + L"\\deno_cache");

    BOOL created = CreateProcessW(
        NULL,
        cmdBuf.data(),
        NULL,
        NULL,
        TRUE,
        CREATE_UNICODE_ENVIRONMENT | CREATE_NO_WINDOW,
        envBlock.data(),
        effectiveDir.c_str(),
        &si,
        &pi
    );

    CloseHandle(hWritePipe);

    if (!created) {
        CloseHandle(hReadPipe);
        if (pExitCode) *pExitCode = -1;
        return L"";
    }

    std::string outStr;
    char buffer[1024];
    DWORD bytesRead = 0;
    DWORD startTime = GetTickCount();
    bool timedOut = false;

    // Non-blocking polling read loop with PeekNamedPipe to prevent pipe deadlocks
    while (true) {
        DWORD bytesAvail = 0;
        if (!PeekNamedPipe(hReadPipe, NULL, 0, NULL, &bytesAvail, NULL)) {
            // Pipe broken (child process closed write handle or exited)
            break;
        }

        if (bytesAvail > 0) {
            DWORD toRead = std::min<DWORD>((DWORD)(sizeof(buffer) - 1), bytesAvail);
            if (ReadFile(hReadPipe, buffer, toRead, &bytesRead, NULL) && bytesRead > 0) {
                buffer[bytesRead] = '\0';
                outStr.append(buffer, bytesRead);
                if (firstLineOnly && outStr.find('\n') != std::string::npos) {
                    break;
                }
                if (outStr.length() > 65536) break;
            }
        } else {
            DWORD waitRes = WaitForSingleObject(pi.hProcess, 50);
            if (waitRes == WAIT_OBJECT_0) {
                // Process terminated; drain remaining pipe buffer
                while (PeekNamedPipe(hReadPipe, NULL, 0, NULL, &bytesAvail, NULL) && bytesAvail > 0) {
                    DWORD toRead = std::min<DWORD>((DWORD)(sizeof(buffer) - 1), bytesAvail);
                    if (ReadFile(hReadPipe, buffer, toRead, &bytesRead, NULL) && bytesRead > 0) {
                        outStr.append(buffer, bytesRead);
                    } else {
                        break;
                    }
                }
                break;
            }
        }

        if (GetTickCount() - startTime > timeoutMs) {
            timedOut = true;
            break;
        }
    }

    if (timedOut) {
        // Kill subprocess outside any locks
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 1000);
        outStr += "\n[Error: Process timed out after " + std::to_string(timeoutMs / 1000) + " seconds]";
    } else {
        WaitForSingleObject(pi.hProcess, 1000);
    }

    if (pExitCode) {
        DWORD dwExit = 0;
        GetExitCodeProcess(pi.hProcess, &dwExit);
        *pExitCode = timedOut ? -1 : (int)dwExit;
    }

    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    CloseHandle(hReadPipe);

    if (firstLineOnly) {
        size_t lineEnd = outStr.find_first_of("\r\n");
        if (lineEnd != std::string::npos) {
            outStr = outStr.substr(0, lineEnd);
        }
    }

    // Convert UTF-8 to wstring
    int wlen = MultiByteToWideChar(CP_UTF8, 0, outStr.c_str(), (int)outStr.length(), NULL, 0);
    if (wlen <= 0) return L"";
    std::wstring result(wlen, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, outStr.c_str(), (int)outStr.length(), &result[0], wlen);
    return Utils::Trim(result);
}

DepChecker::GitHubReleaseResult DepChecker::FetchGitHubLatestRelease(const std::wstring& repo, std::vector<std::wstring>* pLogLines) {
    auto addLog = [&](const std::wstring& line) {
        if (pLogLines) pLogLines->push_back(line);
    };

    GitHubReleaseResult res;
    HINTERNET hSession = WinHttpOpen(L"AVD-Client/1.0",
                                     WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                     WINHTTP_NO_PROXY_NAME,
                                     WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) {
        DWORD err = GetLastError();
        res.errorMessage = L"Failed to initialize HTTP client (WinHTTP error " + std::to_wstring(err) + L")";
        addLog(L"⚠ " + res.errorMessage);
        return res;
    }

    // Fail-fast network timeouts: Resolve (2s), Connect (3s), Send (2s), Receive (3s)
    WinHttpSetTimeouts(hSession, 2000, 3000, 2000, 3000);
    addLog(L"Querying GitHub API (https://api.github.com/repos/" + repo + L"/releases/latest)...");

    HINTERNET hConnect = WinHttpConnect(hSession, L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!hConnect) {
        DWORD err = GetLastError();
        WinHttpCloseHandle(hSession);
        if (err == ERROR_WINHTTP_NAME_NOT_RESOLVED) {
            res.errorMessage = L"DNS resolution failed (no internet or api.github.com blocked)";
        } else {
            res.errorMessage = L"Failed to connect to api.github.com (error " + std::to_wstring(err) + L")";
        }
        addLog(L"⚠ " + res.errorMessage);
        return res;
    }

    std::wstring path = L"/repos/" + repo + L"/releases/latest";
    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", path.c_str(),
                                           NULL, WINHTTP_NO_REFERER,
                                           WINHTTP_DEFAULT_ACCEPT_TYPES,
                                           WINHTTP_FLAG_SECURE);
    if (!hRequest) {
        DWORD err = GetLastError();
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        res.errorMessage = L"Failed to create HTTP request (error " + std::to_wstring(err) + L")";
        addLog(L"⚠ " + res.errorMessage);
        return res;
    }

    std::wstring headers = L"User-Agent: AVD-Downloader\r\nAccept: application/vnd.github.v3+json\r\n";
    WinHttpAddRequestHeaders(hRequest, headers.c_str(), (DWORD)-1, WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);

    addLog(L"Sending HTTP GET request...");
    if (!WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) {
        DWORD err = GetLastError();
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        if (err == ERROR_WINHTTP_NAME_NOT_RESOLVED) {
            res.errorMessage = L"DNS resolution failed (no internet connection or api.github.com unreachable)";
        } else if (err == ERROR_WINHTTP_CANNOT_CONNECT) {
            res.errorMessage = L"Cannot connect to api.github.com (server down or connection blocked)";
        } else if (err == ERROR_WINHTTP_TIMEOUT) {
            res.errorMessage = L"Connection timed out while contacting api.github.com";
        } else if (err == ERROR_WINHTTP_SECURE_FAILURE) {
            res.errorMessage = L"SSL/TLS security negotiation failed with api.github.com";
        } else {
            res.errorMessage = L"Network request failed (WinHTTP error " + std::to_wstring(err) + L")";
        }
        addLog(L"⚠ " + res.errorMessage);
        return res;
    }

    if (!WinHttpReceiveResponse(hRequest, NULL)) {
        DWORD err = GetLastError();
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        if (err == ERROR_WINHTTP_TIMEOUT) {
            res.errorMessage = L"Timed out waiting for response from api.github.com";
        } else {
            res.errorMessage = L"Failed to receive response from api.github.com (error " + std::to_wstring(err) + L")";
        }
        addLog(L"⚠ " + res.errorMessage);
        return res;
    }

    DWORD statusCode = 0;
    DWORD scSize = sizeof(statusCode);
    if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &scSize, WINHTTP_NO_HEADER_INDEX)) {
        res.httpStatusCode = statusCode;
    }
    addLog(L"HTTP status: " + std::to_wstring(statusCode));

    std::string response;
    DWORD bytesAvailable = 0;
    while (WinHttpQueryDataAvailable(hRequest, &bytesAvailable) && bytesAvailable > 0) {
        std::vector<char> buffer(bytesAvailable + 1);
        DWORD bytesRead = 0;
        if (WinHttpReadData(hRequest, buffer.data(), bytesAvailable, &bytesRead) && bytesRead > 0) {
            response.append(buffer.data(), bytesRead);
        }
        if (response.size() > 65536) break;
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);

    if (statusCode == 200) {
        size_t tagPos = response.find("\"tag_name\":");
        if (tagPos != std::string::npos) {
            size_t start = response.find("\"", tagPos + 11);
            if (start != std::string::npos) {
                size_t end = response.find("\"", start + 1);
                if (end != std::string::npos) {
                    res.tagName = response.substr(start + 1, end - start - 1);
                    res.success = true;
                    addLog(L"Release tag verified: '" + std::wstring(res.tagName.begin(), res.tagName.end()) + L"' (" + std::to_wstring(response.size()) + L" bytes payload)");
                    return res;
                }
            }
        }
        res.errorMessage = L"GitHub returned HTTP 200, but no 'tag_name' field was found in release JSON.";
        addLog(L"⚠ " + res.errorMessage);
        return res;
    }

    if (statusCode == 403) {
        res.errorMessage = L"GitHub API rate limit exceeded (HTTP 403). Unauthenticated requests are limited to 60/hr. Try again later.";
        addLog(L"⚠ " + res.errorMessage);
        return res;
    }

    if (statusCode == 404) {
        res.errorMessage = L"Repository or release not found on GitHub (HTTP 404).";
        addLog(L"⚠ " + res.errorMessage);
        return res;
    }

    if (statusCode >= 500 && statusCode < 600) {
        res.errorMessage = L"GitHub server error (HTTP " + std::to_wstring(statusCode) + L"). GitHub may be experiencing an outage.";
        addLog(L"⚠ " + res.errorMessage);
        return res;
    }

    res.errorMessage = L"GitHub request failed with HTTP error " + std::to_wstring(statusCode);
    addLog(L"⚠ " + res.errorMessage);
    return res;
}

std::string DepChecker::FetchGitHubLatestTag(const std::wstring& repo) {
    auto res = FetchGitHubLatestRelease(repo, nullptr);
    return res.success ? res.tagName : "";
}

static std::wstring FormatComponentLocation(const Utils::ResolvedComponent& comp) {
    std::wstring loc;
    if (comp.hasBoth) {
        loc = L"• Location: " + comp.path + L" [Program Folder (Priority: System PATH ignored)]";
    } else if (comp.inProgramFolder) {
        if (comp.isSubfolder) {
            loc = L"• Location: " + comp.path + L" [AVD Subfolder: " + comp.parentDir + L"]";
        } else {
            loc = L"• Location: " + comp.path + L" [Program Folder]";
        }
    } else {
        loc = L"• Location: " + comp.path + L" [System PATH]";
    }
    if (comp.candidateCount > 1) {
        loc += L"\n• Selection: Selected 1 of " + std::to_wstring(comp.candidateCount) + L" copies in AVD (shallowest depth, newest, path)";
    }
    return loc;
}

void DepChecker::CheckLocalYtDlp() {
    auto comp = Utils::ResolveComponent(m_appDir, L"yt-dlp.exe");

    m_ytDlp.inProgramFolder = comp.inProgramFolder;
    m_ytDlp.isSubfolder = comp.isSubfolder;
    m_ytDlp.inSystemPath = comp.inSystemPath;
    m_ytDlp.hasBoth = comp.hasBoth;
    m_ytDlp.candidateCount = comp.candidateCount;
    m_ytDlp.parentDir = comp.parentDir;

    if (!comp.found) {
        m_ytDlp.localPath = L"";
        m_ytDlp.localVersion = L"";
        m_ytDlp.locationDesc = L"(Not found in program folder or system PATH)";
        m_ytDlp.state = DepState::Missing;
        m_ytDlp.badgeText = L"yt-dlp: Missing!";
        m_ytDlp.tooltipText = L"yt-dlp: Missing (Required!)\n"
                              L"• Status: Red (Not installed)\n"
                              L"• Checked program folder and system PATH (neither found).\n"
                              L"• Place yt-dlp.exe into AVD folder or install to system PATH.";
        m_ytDlp.AppendLog(L"Local binary check: yt-dlp.exe NOT FOUND in program folder or system PATH.");
        return;
    }

    m_ytDlp.localPath = comp.path;
    m_ytDlp.locationDesc = FormatComponentLocation(comp);
    std::wstring out = RunProcessGetOutput(comp.path, L"--version", 3000, true);
    if (out.empty()) {
        m_ytDlp.localVersion = L"Installed";
    } else {
        m_ytDlp.localVersion = out;
    }
    m_ytDlp.state = DepState::Latest; // default to green until online check
    m_ytDlp.badgeText = L"yt-dlp: " + m_ytDlp.localVersion;

    m_ytDlp.tooltipText = L"yt-dlp: Installed (" + m_ytDlp.localVersion + L")\n"
                          L"• Status: Ready (Core downloader engine)\n"
                          + m_ytDlp.locationDesc + L"\n"
                          L"• Click this button to view details or check for updates.";
    m_ytDlp.AppendLog(L"Local binary found: " + comp.path + L" (Version: " + m_ytDlp.localVersion + L")");
}

void DepChecker::CheckLocalDeno() {
    auto comp = Utils::ResolveComponent(m_appDir, L"deno.exe");

    m_deno.inProgramFolder = comp.inProgramFolder;
    m_deno.isSubfolder = comp.isSubfolder;
    m_deno.inSystemPath = comp.inSystemPath;
    m_deno.hasBoth = comp.hasBoth;
    m_deno.candidateCount = comp.candidateCount;
    m_deno.parentDir = comp.parentDir;

    if (!comp.found) {
        m_deno.localPath = L"";
        m_deno.localVersion = L"";
        m_deno.locationDesc = L"(Not found in program folder or system PATH)";
        m_deno.state = DepState::Missing;
        m_deno.badgeText = L"Deno: Missing!";
        m_deno.tooltipText = L"Deno: Missing (Required for YouTube)\n"
                             L"• Status: Red (Not installed)\n"
                             L"• Checked program folder and system PATH (neither found).\n"
                             L"• Required by yt-dlp to solve YouTube anti-bot JS challenges.\n"
                             L"• Place deno.exe into AVD folder or install to system PATH.";
        m_deno.AppendLog(L"Local binary check: deno.exe NOT FOUND in program folder or system PATH.");
        return;
    }

    m_deno.localPath = comp.path;
    m_deno.locationDesc = FormatComponentLocation(comp);
    std::wstring out = RunProcessGetOutput(comp.path, L"--version", 3000, true);
    std::wstring ver = out;
    if (ver.rfind(L"deno ", 0) == 0) {
        ver = ver.substr(5);
        size_t sp = ver.find(L' ');
        if (sp != std::wstring::npos) ver = ver.substr(0, sp);
    }
    if (ver.empty()) ver = L"Installed";

    m_deno.localVersion = ver;
    m_deno.state = DepState::Latest; // default to green until online check
    m_deno.badgeText = L"Deno: " + ver;

    m_deno.tooltipText = L"Deno: Installed (" + ver + L")\n"
                         L"• Status: Ready (JavaScript solver for YouTube)\n"
                         + m_deno.locationDesc + L"\n"
                         L"• Click this button to view details.";
    m_deno.AppendLog(L"Local binary found: " + comp.path + L" (Version: " + ver + L")");
}

void DepChecker::CheckLocalFFmpeg() {
    auto comp = Utils::ResolveComponent(m_appDir, L"ffmpeg.exe");

    m_ffmpeg.inProgramFolder = comp.inProgramFolder;
    m_ffmpeg.isSubfolder = comp.isSubfolder;
    m_ffmpeg.inSystemPath = comp.inSystemPath;
    m_ffmpeg.hasBoth = comp.hasBoth;
    m_ffmpeg.candidateCount = comp.candidateCount;
    m_ffmpeg.parentDir = comp.parentDir;

    if (!comp.found) {
        m_ffmpeg.localPath = L"";
        m_ffmpeg.localVersion = L"";
        m_ffmpeg.locationDesc = L"(Not found in program folder or system PATH)";
        m_ffmpeg.state = DepState::Missing;
        m_ffmpeg.badgeText = L"FFmpeg: Missing!";
        m_ffmpeg.tooltipText = L"FFmpeg: Missing in system / folder\n"
                               L"• Status: Red (Not found)\n"
                               L"• Checked program folder and system PATH (neither found).\n"
                               L"• Needed by yt-dlp to convert audio to MP3 and remux formats.\n"
                               L"• Place ffmpeg.exe into AVD folder or install to system PATH.";
        m_ffmpeg.AppendLog(L"Local binary check: ffmpeg.exe NOT FOUND in program folder or system PATH.");
        return;
    }

    m_ffmpeg.localPath = comp.path;
    m_ffmpeg.locationDesc = FormatComponentLocation(comp);
    std::wstring out = RunProcessGetOutput(comp.path, L"-version", 3000, true);
    std::wstring ver = out;
    size_t vpos = ver.find(L"version ");
    if (vpos != std::wstring::npos) {
        ver = ver.substr(vpos + 8);
        size_t dash = ver.find_first_of(L"- ");
        if (dash != std::wstring::npos) ver = ver.substr(0, dash);
    }
    if (ver.empty()) ver = L"Installed";

    m_ffmpeg.localVersion = ver;
    m_ffmpeg.state = DepState::Latest; // default to green until online check
    m_ffmpeg.badgeText = L"FFmpeg: " + ver;

    m_ffmpeg.tooltipText = L"FFmpeg: Installed (" + ver + L")\n"
                           L"• Status: Ready (Stream muxer & audio converter)\n"
                           + m_ffmpeg.locationDesc + L"\n"
                           L"• Click this button to view details.";
    m_ffmpeg.AppendLog(L"Local binary found: " + comp.path + L" (Version: " + ver + L")");
}

void DepChecker::CheckLocalAvd() {
    wchar_t exeBuf[MAX_PATH] = { 0 };
    DWORD len = GetModuleFileNameW(NULL, exeBuf, MAX_PATH);
    std::wstring exePath = (len > 0 && len < MAX_PATH) ? std::wstring(exeBuf) : (m_appDir + L"\\AVD.exe");

    m_avd.inProgramFolder = true;
    m_avd.isSubfolder = false;
    m_avd.inSystemPath = false;
    m_avd.hasBoth = false;
    m_avd.candidateCount = 1;
    m_avd.parentDir = m_appDir;
    m_avd.localPath = exePath;
    m_avd.localVersion = AVD_VERSION_WSTR;
    m_avd.locationDesc = L"• Location: " + exePath + L" [Running Application]";
    m_avd.state = DepState::Latest;
    m_avd.badgeText = L"AVD: v" AVD_VERSION_WSTR;
    m_avd.tooltipText = L"AVD - Advanced Video Downloader (v" AVD_VERSION_WSTR L")\n"
                        L"• Status: Ready\n"
                        + m_avd.locationDesc + L"\n"
                        L"• Click to view version info and check GitHub releases.";
    m_avd.AppendLog(L"Current application binary: " + exePath + L" (Version: " AVD_VERSION_WSTR L")");
}

void DepChecker::CheckLocalAll() {
    std::lock_guard<std::mutex> lock(m_mutex);
    CheckLocalAvd();
    CheckLocalYtDlp();
    CheckLocalDeno();
    CheckLocalFFmpeg();
}

void DepChecker::CheckOnlineAvd() {
    std::vector<std::wstring> logs;
    logs.push_back(L"Starting online release check for AVD...");
    auto resA = FetchGitHubLatestRelease(L"AnarogTheDragon/Advanced-Video-Downloader", &logs);
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (const auto& line : logs) {
            m_avd.AppendLog(line);
        }
        m_avd.lastCheckTime = GetTickCount();
        if (resA.success) {
            m_avd.lastCheckError.clear();
            std::string aTag = resA.tagName;
            if (!aTag.empty() && (aTag[0] == 'v' || aTag[0] == 'V')) {
                aTag = aTag.substr(1);
            }
            std::wstring wATag(aTag.begin(), aTag.end());
            m_avd.latestVersion = wATag;
            if (CompareSemver(m_avd.localVersion, wATag) < 0) {
                m_avd.state = DepState::Outdated;
                m_avd.badgeText = L"AVD: New " + wATag;
                m_avd.tooltipText = L"AVD: Update Available! (v" + m_avd.localVersion + L" -> v" + wATag + L")\n"
                                    L"• Status: Yellow (New GitHub release available)\n"
                                    + m_avd.locationDesc + L"\n"
                                    L"• Click this badge to download the latest release.";
                m_avd.AppendLog(L"Status updated: Update available (Installed " + m_avd.localVersion + L" < Latest " + wATag + L")");
            } else {
                m_avd.state = DepState::Latest;
                m_avd.badgeText = L"AVD: v" + m_avd.localVersion;
                m_avd.tooltipText = L"AVD: Latest Version in Use (v" + m_avd.localVersion + L")\n"
                                    L"• Status: Green (Up to date)\n"
                                    + m_avd.locationDesc + L"\n"
                                    L"• Click to view release details.";
                m_avd.AppendLog(L"Status updated: Up to date (" + m_avd.localVersion + L")");
            }
        } else {
            m_avd.lastCheckError = resA.errorMessage;
            m_avd.AppendLog(L"Check completed with error: " + resA.errorMessage);
            m_avd.tooltipText = L"AVD - Advanced Video Downloader (v" + m_avd.localVersion + L")\n"
                                L"• Status: Ready\n"
                                + m_avd.locationDesc + L"\n"
                                L"• ⚠ Online check failed: " + resA.errorMessage + L"\n"
                                L"• Click to view details or retry.";
        }
    }
}

void DepChecker::CheckOnlineYtDlp() {
    std::vector<std::wstring> logs;
    logs.push_back(L"Starting online update check for yt-dlp...");
    auto resY = FetchGitHubLatestRelease(L"yt-dlp/yt-dlp", &logs);
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (const auto& line : logs) {
            m_ytDlp.AppendLog(line);
        }
        m_ytDlp.lastCheckTime = GetTickCount();
        if (resY.success) {
            m_ytDlp.lastCheckError.clear();
            std::wstring wYTag(resY.tagName.begin(), resY.tagName.end());
            m_ytDlp.latestVersion = wYTag;
            if (m_ytDlp.state != DepState::Missing) {
                std::wstring locInfo = m_ytDlp.locationDesc;
                if (CompareDateVersion(m_ytDlp.localVersion, wYTag) < 0) {
                    m_ytDlp.state = DepState::Outdated;
                    m_ytDlp.badgeText = L"yt-dlp: New " + wYTag;
                    m_ytDlp.tooltipText = L"yt-dlp: Update Available! (" + m_ytDlp.localVersion + L" -> " + wYTag + L")\n"
                                          L"• Status: Yellow (Not last version)\n"
                                          + locInfo + L"\n"
                                          L"• Click this button to update automatically.";
                    m_ytDlp.AppendLog(L"Status updated: Outdated (Installed " + m_ytDlp.localVersion + L" < Latest " + wYTag + L")");
                } else {
                    m_ytDlp.state = DepState::Latest;
                    m_ytDlp.badgeText = L"yt-dlp: " + m_ytDlp.localVersion;
                    m_ytDlp.tooltipText = L"yt-dlp: Latest Version in Use (" + m_ytDlp.localVersion + L")\n"
                                          L"• Status: Green (Up to date)\n"
                                          + locInfo + L"\n"
                                          L"• Click this button to view details.";
                    m_ytDlp.AppendLog(L"Status updated: Up to date (" + m_ytDlp.localVersion + L")");
                }
            }
        } else {
            m_ytDlp.lastCheckError = resY.errorMessage;
            m_ytDlp.AppendLog(L"Check completed with error: " + resY.errorMessage);
            if (m_ytDlp.state != DepState::Missing) {
                m_ytDlp.tooltipText = L"yt-dlp: Installed (" + m_ytDlp.localVersion + L")\n"
                                      L"• Status: Ready (Core downloader engine)\n"
                                      + m_ytDlp.locationDesc + L"\n"
                                      L"• ⚠ Online check failed: " + resY.errorMessage + L"\n"
                                      L"• Click this button to view details or retry.";
            }
        }
    }
}

void DepChecker::CheckOnlineDeno() {
    std::vector<std::wstring> logs;
    logs.push_back(L"Starting online update check for Deno...");
    auto resD = FetchGitHubLatestRelease(L"denoland/deno", &logs);
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (const auto& line : logs) {
            m_deno.AppendLog(line);
        }
        m_deno.lastCheckTime = GetTickCount();
        if (resD.success) {
            m_deno.lastCheckError.clear();
            std::string dTag = resD.tagName;
            if (!dTag.empty() && (dTag[0] == 'v' || dTag[0] == 'V')) {
                dTag = dTag.substr(1);
            }
            std::wstring wDTag(dTag.begin(), dTag.end());
            m_deno.latestVersion = wDTag;
            if (m_deno.state != DepState::Missing) {
                std::wstring locInfo = m_deno.locationDesc;
                if (CompareSemver(m_deno.localVersion, wDTag) < 0) {
                    m_deno.state = DepState::Outdated;
                    m_deno.badgeText = L"Deno: New " + wDTag;
                    m_deno.tooltipText = L"Deno: Update Available! (" + m_deno.localVersion + L" -> " + wDTag + L")\n"
                                          L"• Status: Yellow (Not last version)\n"
                                          + locInfo + L"\n"
                                          L"• Click this button for update details.";
                    m_deno.AppendLog(L"Status updated: Outdated (Installed " + m_deno.localVersion + L" < Latest " + wDTag + L")");
                } else {
                    m_deno.state = DepState::Latest;
                    m_deno.badgeText = L"Deno: " + m_deno.localVersion;
                    m_deno.tooltipText = L"Deno: Latest Version in Use (" + m_deno.localVersion + L")\n"
                                          L"• Status: Green (Up to date)\n"
                                          + locInfo + L"\n"
                                          L"• Click this button for details.";
                    m_deno.AppendLog(L"Status updated: Up to date (" + m_deno.localVersion + L")");
                }
            }
        } else {
            m_deno.lastCheckError = resD.errorMessage;
            m_deno.AppendLog(L"Check completed with error: " + resD.errorMessage);
            if (m_deno.state != DepState::Missing) {
                m_deno.tooltipText = L"Deno: Installed (" + m_deno.localVersion + L")\n"
                                      L"• Status: Ready (JavaScript solver for YouTube)\n"
                                      + m_deno.locationDesc + L"\n"
                                      L"• ⚠ Online check failed: " + resD.errorMessage + L"\n"
                                      L"• Click this button for details.";
            }
        }
    }
}

void DepChecker::CheckOnlineFFmpeg() {
    std::vector<std::wstring> logs;
    logs.push_back(L"Starting online update check for FFmpeg...");
    auto resF = FetchGitHubLatestRelease(L"GyanD/codexffmpeg", &logs);
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (const auto& line : logs) {
            m_ffmpeg.AppendLog(line);
        }
        m_ffmpeg.lastCheckTime = GetTickCount();
        if (resF.success) {
            m_ffmpeg.lastCheckError.clear();
            std::string fTag = resF.tagName;
            if (!fTag.empty() && (fTag[0] == 'v' || fTag[0] == 'V')) {
                fTag = fTag.substr(1);
            }
            std::wstring wFTag(fTag.begin(), fTag.end());
            m_ffmpeg.latestVersion = wFTag;
            if (m_ffmpeg.state != DepState::Missing) {
                std::wstring locInfo = m_ffmpeg.locationDesc;
                if (CompareSemver(m_ffmpeg.localVersion, wFTag) < 0) {
                    m_ffmpeg.state = DepState::Outdated;
                    m_ffmpeg.badgeText = L"FFmpeg: New " + wFTag;
                    m_ffmpeg.tooltipText = L"FFmpeg: Update Available (" + m_ffmpeg.localVersion + L" -> " + wFTag + L")\n"
                                           L"• Status: Yellow (Not last version, but installed and working)\n"
                                           + locInfo + L"\n"
                                           L"• Click this button for details.";
                    m_ffmpeg.AppendLog(L"Status updated: Outdated (Installed " + m_ffmpeg.localVersion + L" < Latest " + wFTag + L")");
                } else {
                    m_ffmpeg.state = DepState::Latest;
                    m_ffmpeg.badgeText = L"FFmpeg: " + m_ffmpeg.localVersion;
                    m_ffmpeg.tooltipText = L"FFmpeg: Latest Version in Use (" + m_ffmpeg.localVersion + L")\n"
                                           L"• Status: Green (Up to date)\n"
                                           + locInfo + L"\n"
                                           L"• Click this button for details.";
                    m_ffmpeg.AppendLog(L"Status updated: Up to date (" + m_ffmpeg.localVersion + L")");
                }
            }
        } else {
            m_ffmpeg.lastCheckError = resF.errorMessage;
            m_ffmpeg.AppendLog(L"Check completed with error: " + resF.errorMessage);
            if (m_ffmpeg.state != DepState::Missing) {
                m_ffmpeg.tooltipText = L"FFmpeg: Installed (" + m_ffmpeg.localVersion + L")\n"
                                       L"• Status: Ready (Stream muxer & audio converter)\n"
                                       + m_ffmpeg.locationDesc + L"\n"
                                       L"• ⚠ Online check failed: " + resF.errorMessage + L"\n"
                                       L"• Click this button for details.";
            }
        }
    }
}

void DepChecker::FetchOnlineVersions() {
    // Run all 4 component & app checks concurrently in parallel threads to eliminate sequential waiting
    m_isCheckingAvd = true;
    m_isCheckingYtDlp = true;
    m_isCheckingDeno = true;
    m_isCheckingFFmpeg = true;
    std::thread t0([this]() { CheckOnlineAvd(); m_isCheckingAvd = false; });
    std::thread t1([this]() { CheckOnlineYtDlp(); m_isCheckingYtDlp = false; });
    std::thread t2([this]() { CheckOnlineDeno(); m_isCheckingDeno = false; });
    std::thread t3([this]() { CheckOnlineFFmpeg(); m_isCheckingFFmpeg = false; });
    t0.join();
    t1.join();
    t2.join();
    t3.join();
}

void DepChecker::StartCheckAsync(bool allowOnline, HWND hExtraNotifyWnd) {
    if (m_isChecking.exchange(true)) return;

    std::thread([this, allowOnline, hExtraNotifyWnd]() {
        // Step 1: Local checks (instant ~50ms, zero network traffic, MITM-safe)
        CheckLocalAll();
        if (!allowOnline) {
            m_isChecking = false;
        }
        if (m_hNotifyWnd && m_notifyMsg) {
            PostMessageW(m_hNotifyWnd, m_notifyMsg, 0, 0);
        }
        if (hExtraNotifyWnd && hExtraNotifyWnd != m_hNotifyWnd) {
            PostMessageW(hExtraNotifyWnd, m_notifyMsg, 0, 0);
        }

        // Step 2: Online GitHub check (ONLY when explicitly requested/enabled)
        if (allowOnline) {
            FetchOnlineVersions();
            // Clear m_isChecking BEFORE posting so UI thread never observes stale IsChecking() == true
            m_isChecking = false;
            if (m_hNotifyWnd && m_notifyMsg) {
                PostMessageW(m_hNotifyWnd, m_notifyMsg, 1, 0);
            }
            if (hExtraNotifyWnd && hExtraNotifyWnd != m_hNotifyWnd) {
                PostMessageW(hExtraNotifyWnd, m_notifyMsg, 1, 0);
            }
        }
    }).detach();
}

void DepChecker::StartCheckSingleAsync(int ctlId, HWND hNotifyWnd) {
    // Guard against duplicate thread spawning if user clicks repeatedly
    if (ctlId == IDC_BTN_DEP_AVD) {
        if (m_isCheckingAvd.exchange(true)) return;
    } else if (ctlId == IDC_BTN_DEP_YTDLP) {
        if (m_isCheckingYtDlp.exchange(true)) return;
    } else if (ctlId == IDC_BTN_DEP_DENO) {
        if (m_isCheckingDeno.exchange(true)) return;
    } else {
        if (m_isCheckingFFmpeg.exchange(true)) return;
    }

    std::thread([this, ctlId, hNotifyWnd]() {
        if (ctlId == IDC_BTN_DEP_AVD) {
            CheckOnlineAvd();
            m_isCheckingAvd = false;
        } else if (ctlId == IDC_BTN_DEP_YTDLP) {
            CheckOnlineYtDlp();
            m_isCheckingYtDlp = false;
        } else if (ctlId == IDC_BTN_DEP_DENO) {
            CheckOnlineDeno();
            m_isCheckingDeno = false;
        } else {
            CheckOnlineFFmpeg();
            m_isCheckingFFmpeg = false;
        }

        if (hNotifyWnd && m_notifyMsg) {
            PostMessageW(hNotifyWnd, m_notifyMsg, 1, 0);
        }
        if (m_hNotifyWnd && m_hNotifyWnd != hNotifyWnd && m_notifyMsg) {
            PostMessageW(m_hNotifyWnd, m_notifyMsg, 1, 0);
        }
    }).detach();
}

bool DepChecker::RunYtDlpUpdate(std::wstring& outOutput) {
    auto comp = Utils::ResolveComponent(m_appDir, L"yt-dlp.exe");
    if (!comp.found) {
        outOutput = L"yt-dlp.exe not found on disk or system PATH.";
        std::lock_guard<std::mutex> lock(m_mutex);
        m_ytDlp.lastUpdateError = outOutput;
        m_ytDlp.AppendLog(L"Update failed: yt-dlp.exe not found.");
        return false;
    }

    std::wstring path = comp.path;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_ytDlp.AppendLog(L"Starting update: " + path + L" -U");
    }

    int exitCode = 0;
    DWORD startTick = GetTickCount();
    std::wstring out = RunProcessGetOutput(path, L"-U", 35000, false, &exitCode, m_appDir);
    DWORD duration = GetTickCount() - startTick;
    outOutput = out;

    bool ok = (exitCode == 0) && (out.find(L"[Error: Process timed out") == std::wstring::npos) && (out.find(L"ERROR:") == std::wstring::npos);

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_ytDlp.AppendLog(L"Update process finished in " + std::to_wstring(duration) + L"ms (Exit code " + std::to_wstring(exitCode) + L")");
        if (!out.empty()) {
            m_ytDlp.AppendLog(L"Output: " + out);
        }
        if (!ok) {
            m_ytDlp.lastUpdateError = out;
            m_ytDlp.AppendLog(L"Update failed or reported notice.");
        } else {
            m_ytDlp.lastUpdateError.clear();
            m_ytDlp.AppendLog(L"Update completed successfully.");
        }
    }

    // Refresh local version
    CheckLocalYtDlp();
    if (m_hNotifyWnd && m_notifyMsg) {
        PostMessageW(m_hNotifyWnd, m_notifyMsg, 2, 0);
    }
    return ok;
}

void DepChecker::RunYtDlpUpdateAsync(HWND hCallbackWnd, UINT callbackMsg) {
    if (m_isUpdating) return;
    m_isUpdating = true;

    std::thread([this, hCallbackWnd, callbackMsg]() {
        std::wstring outOutput;
        bool ok = RunYtDlpUpdate(outOutput);
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_lastUpdateOutput = outOutput;
            m_isUpdating = false;
        }
        if (hCallbackWnd && callbackMsg) {
            PostMessageW(hCallbackWnd, callbackMsg, ok ? 1 : 0, 0);
        }
    }).detach();
}

bool DepChecker::RunDenoUpgrade(std::wstring& outOutput) {
    auto comp = Utils::ResolveComponent(m_appDir, L"deno.exe");
    if (!comp.found) {
        outOutput = L"deno.exe not found on disk or system PATH.";
        std::lock_guard<std::mutex> lock(m_mutex);
        m_deno.lastUpdateError = outOutput;
        m_deno.AppendLog(L"Upgrade failed: deno.exe not found.");
        return false;
    }

    std::wstring path = comp.path;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_deno.AppendLog(L"Starting upgrade: " + path + L" upgrade");
    }

    int exitCode = 0;
    DWORD startTick = GetTickCount();
    std::wstring out = RunProcessGetOutput(path, L"upgrade", 35000, false, &exitCode, m_appDir);
    DWORD duration = GetTickCount() - startTick;
    outOutput = out;

    bool ok = (exitCode == 0) && (out.find(L"[Error: Process timed out") == std::wstring::npos) && (out.find(L"error:") == std::wstring::npos);

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_deno.AppendLog(L"Upgrade process finished in " + std::to_wstring(duration) + L"ms (Exit code " + std::to_wstring(exitCode) + L")");
        if (!out.empty()) {
            m_deno.AppendLog(L"Output: " + out);
        }
        if (!ok) {
            m_deno.lastUpdateError = out;
            m_deno.AppendLog(L"Upgrade failed or reported notice.");
        } else {
            m_deno.lastUpdateError.clear();
            m_deno.AppendLog(L"Upgrade completed successfully.");
        }
    }

    // Refresh local version
    CheckLocalDeno();
    if (m_hNotifyWnd && m_notifyMsg) {
        PostMessageW(m_hNotifyWnd, m_notifyMsg, 2, 0);
    }
    return ok;
}

void DepChecker::RunDenoUpgradeAsync(HWND hCallbackWnd, UINT callbackMsg) {
    if (m_isUpdating) return;
    m_isUpdating = true;

    std::thread([this, hCallbackWnd, callbackMsg]() {
        std::wstring outOutput;
        bool ok = RunDenoUpgrade(outOutput);
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_lastUpdateOutput = outOutput;
            m_isUpdating = false;
        }
        if (hCallbackWnd && callbackMsg) {
            PostMessageW(hCallbackWnd, callbackMsg, ok ? 1 : 0, 0);
        }
    }).detach();
}

std::wstring DepChecker::GetLastUpdateOutput() {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_lastUpdateOutput;
}

bool DepChecker::IsChecking() const {
    return m_isChecking;
}

bool DepChecker::IsUpdating() const {
    return m_isUpdating;
}
