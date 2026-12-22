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
#include <cctype>
#include <chrono>

namespace {

std::wstring Utf8ToWideDep(const std::string& s) {
    if (s.empty()) return L"";
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.length(), NULL, 0);
    if (len <= 0) return L"";
    std::wstring out(len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.length(), &out[0], len);
    return out;
}

std::string ToLowerAscii(std::string s) {
    for (char& c : s) c = (char)tolower((unsigned char)c);
    return s;
}

std::wstring ToLowerWide(std::wstring s) {
    for (wchar_t& c : s) c = towlower(c);
    return s;
}

bool EndsWithInsensitive(const std::string& str, const std::string& suffix) {
    if (str.size() < suffix.size()) return false;
    std::string tail = ToLowerAscii(str.substr(str.size() - suffix.size()));
    return tail == ToLowerAscii(suffix);
}

bool StartsWithInsensitive(const std::string& str, const std::string& prefix) {
    if (str.size() < prefix.size()) return false;
    std::string head = ToLowerAscii(str.substr(0, prefix.size()));
    return head == ToLowerAscii(prefix);
}

void KillProcessTreeByPid(DWORD pid) {
    if (pid == 0) return;
    std::wstring killCmd = L"taskkill /F /T /PID " + std::to_wstring(pid);
    STARTUPINFOW si = { sizeof(si) };
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi = { 0 };
    std::vector<wchar_t> cmdBuf(killCmd.begin(), killCmd.end());
    cmdBuf.push_back(L'\0');
    if (CreateProcessW(NULL, cmdBuf.data(), NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        WaitForSingleObject(pi.hProcess, 1000);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
    }
}

// Lightweight recursive JSON parser for GitHub Releases API responses
struct RelJson {
    enum Type { Null, Bool, Number, String, Array, Object } type = Null;
    double numVal = 0.0;
    std::string strVal;
    std::vector<RelJson> arrVal;
    std::vector<std::pair<std::string, RelJson>> objVal;

    const RelJson* Find(const char* key) const {
        if (type != Object) return nullptr;
        for (const auto& kv : objVal) {
            if (kv.first == key) return &kv.second;
        }
        return nullptr;
    }
};

class RelJsonParser {
public:
    explicit RelJsonParser(const std::string& src) : m_src(src), m_pos(0) {}

    bool Parse(RelJson& out) {
        SkipWs();
        if (!ParseValue(out, 0)) return false;
        return true;
    }

private:
    void SkipWs() {
        while (m_pos < m_src.size() && (unsigned char)m_src[m_pos] <= 32) m_pos++;
    }

    static int HexDigit(char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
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
                        if (m_pos + 4 > m_src.size()) return false;
                        unsigned int cp = 0;
                        for (int i = 0; i < 4; ++i) {
                            int d = HexDigit(m_src[m_pos++]);
                            if (d < 0) return false;
                            cp = (cp << 4) | (unsigned int)d;
                        }
                        if (cp <= 0x7F) out += (char)cp;
                        else if (cp <= 0x7FF) {
                            out += (char)(0xC0 | ((cp >> 6) & 0x1F));
                            out += (char)(0x80 | (cp & 0x3F));
                        } else {
                            out += (char)(0xE0 | ((cp >> 12) & 0x0F));
                            out += (char)(0x80 | ((cp >> 6) & 0x3F));
                            out += (char)(0x80 | (cp & 0x3F));
                        }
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

    bool ParseValue(RelJson& out, int depth) {
        if (depth > 24) return false;
        SkipWs();
        if (m_pos >= m_src.size()) return false;
        char c = m_src[m_pos];
        if (c == '{') return ParseObject(out, depth + 1);
        if (c == '[') return ParseArray(out, depth + 1);
        if (c == '\"') {
            out.type = RelJson::String;
            return ParseString(out.strVal);
        }
        if (c == 't' && m_src.compare(m_pos, 4, "true") == 0) {
            m_pos += 4;
            out.type = RelJson::Bool;
            return true;
        }
        if (c == 'f' && m_src.compare(m_pos, 5, "false") == 0) {
            m_pos += 5;
            out.type = RelJson::Bool;
            return true;
        }
        if (c == 'n' && m_src.compare(m_pos, 4, "null") == 0) {
            m_pos += 4;
            out.type = RelJson::Null;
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
                out.type = RelJson::Number;
                return true;
            } catch (...) {
                return false;
            }
        }
        return false;
    }

    bool ParseArray(RelJson& out, int depth) {
        m_pos++; // '['
        out.type = RelJson::Array;
        SkipWs();
        if (m_pos < m_src.size() && m_src[m_pos] == ']') {
            m_pos++;
            return true;
        }
        while (m_pos < m_src.size()) {
            RelJson elem;
            if (!ParseValue(elem, depth)) return false;
            out.arrVal.push_back(std::move(elem));
            SkipWs();
            if (m_pos >= m_src.size()) return false;
            if (m_src[m_pos] == ']') { m_pos++; return true; }
            if (m_src[m_pos] != ',') return false;
            m_pos++;
        }
        return false;
    }

    bool ParseObject(RelJson& out, int depth) {
        m_pos++; // '{'
        out.type = RelJson::Object;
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
            RelJson val;
            if (!ParseValue(val, depth)) return false;
            out.objVal.emplace_back(std::move(key), std::move(val));
            SkipWs();
            if (m_pos >= m_src.size()) return false;
            if (m_src[m_pos] == '}') { m_pos++; return true; }
            if (m_src[m_pos] != ',') return false;
            m_pos++;
        }
        return false;
    }

    const std::string& m_src;
    size_t m_pos = 0;
};

// Redirect-based fallback when GitHub API returns 403 rate limit (does not consume API quota)
bool FetchGitHubReleaseViaRedirectFallback(const std::wstring& repo,
                                           DepChecker::GitHubReleaseResult& outRes,
                                           std::vector<std::wstring>* pLogLines,
                                           const std::atomic<bool>* pCancelFlag) {
    auto addLog = [&](const std::wstring& line) {
        if (pLogLines) pLogLines->push_back(line);
    };
    if (pCancelFlag && pCancelFlag->load()) return false;

    HINTERNET hSession = WinHttpOpen(L"AVD-Client/1.0",
                                     WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                     WINHTTP_NO_PROXY_NAME,
                                     WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) return false;
    WinHttpSetTimeouts(hSession, 3000, 4000, 3000, 5000);

    HINTERNET hConnect = WinHttpConnect(hSession, L"github.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        return false;
    }

    std::wstring path = L"/" + repo + L"/releases/latest";
    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"HEAD", path.c_str(),
                                            NULL, WINHTTP_NO_REFERER,
                                            WINHTTP_DEFAULT_ACCEPT_TYPES,
                                            WINHTTP_FLAG_SECURE);
    if (!hRequest) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return false;
    }

    DWORD disableRedirects = WINHTTP_DISABLE_REDIRECTS;
    WinHttpSetOption(hRequest, WINHTTP_OPTION_DISABLE_FEATURE, &disableRedirects, sizeof(disableRedirects));
    WinHttpAddRequestHeaders(hRequest, L"User-Agent: AVD-Downloader\r\n", (DWORD)-1,
                             WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);

    bool ok = false;
    if (WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(hRequest, NULL)) {
        DWORD statusCode = 0;
        DWORD scSize = sizeof(statusCode);
        WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &scSize, WINHTTP_NO_HEADER_INDEX);
        if (statusCode == 301 || statusCode == 302 || statusCode == 303 || statusCode == 307 || statusCode == 308) {
            DWORD locBytes = 0;
            WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX,
                                NULL, &locBytes, WINHTTP_NO_HEADER_INDEX);
            if (locBytes > 0) {
                std::vector<wchar_t> locBuf(locBytes / sizeof(wchar_t) + 2, L'\0');
                if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX,
                                        locBuf.data(), &locBytes, WINHTTP_NO_HEADER_INDEX)) {
                    std::wstring loc(locBuf.data());
                    size_t tagMarker = loc.find(L"/releases/tag/");
                    if (tagMarker != std::wstring::npos) {
                        std::wstring wTag = loc.substr(tagMarker + 14);
                        size_t q = wTag.find_first_of(L"?#/");
                        if (q != std::wstring::npos) wTag = wTag.substr(0, q);
                        if (!wTag.empty()) {
                            std::string tag(wTag.begin(), wTag.end());
                            std::string repoUtf8(repo.begin(), repo.end());
                            outRes.tagName = tag;
                            outRes.success = true;
                            outRes.httpStatusCode = 200;
                            outRes.errorMessage.clear();
                            outRes.assets.clear();

                            // Populate canonical Windows x64 release asset URL for known repos
                            std::string repoLow = ToLowerAscii(repoUtf8);
                            std::string cleanVer = (!tag.empty() && (tag[0] == 'v' || tag[0] == 'V')) ? tag.substr(1) : tag;
                            if (repoLow == "yt-dlp/yt-dlp") {
                                outRes.assets.push_back({ "yt-dlp.exe", "https://github.com/yt-dlp/yt-dlp/releases/download/" + tag + "/yt-dlp.exe", 0 });
                            } else if (repoLow == "denoland/deno") {
                                outRes.assets.push_back({ "deno-x86_64-pc-windows-msvc.zip", "https://github.com/denoland/deno/releases/download/" + tag + "/deno-x86_64-pc-windows-msvc.zip", 0 });
                            } else if (repoLow == "gyand/codexffmpeg") {
                                std::string fname = "ffmpeg-" + cleanVer + "-essentials_build.zip";
                                outRes.assets.push_back({ fname, "https://github.com/GyanD/codexffmpeg/releases/download/" + tag + "/" + fname, 0 });
                            } else if (repoLow == "anarogthedragon/advanced-video-downloader") {
                                outRes.assets.push_back({ "AVD.exe", "https://github.com/AnarogTheDragon/Advanced-Video-Downloader/releases/download/" + tag + "/AVD.exe", 0 });
                            }
                            addLog(L"GitHub redirect fallback succeeded: tag '" + wTag + L"'");
                            ok = true;
                        }
                    }
                }
            }
        }
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return ok;
}

std::wstring FormatComponentLocation(const Utils::ResolvedComponent& comp) {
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
        loc = L"• Location: " + comp.path + L" [System PATH - read-only]";
    }
    if (comp.candidateCount > 1) {
        loc += L"\n• Selection: Selected 1 of " + std::to_wstring(comp.candidateCount) + L" copies in AVD (shallowest depth, newest, path)";
    }
    return loc;
}

std::wstring GetRepoForCtlId(int ctlId) {
    if (ctlId == IDC_BTN_DEP_AVD) return L"AnarogTheDragon/Advanced-Video-Downloader";
    if (ctlId == IDC_BTN_DEP_YTDLP) return L"yt-dlp/yt-dlp";
    if (ctlId == IDC_BTN_DEP_DENO) return L"denoland/deno";
    return L"GyanD/codexffmpeg";
}

std::wstring GetExeNameForCtlId(int ctlId) {
    if (ctlId == IDC_BTN_DEP_AVD) return L"AVD.exe";
    if (ctlId == IDC_BTN_DEP_YTDLP) return L"yt-dlp.exe";
    if (ctlId == IDC_BTN_DEP_DENO) return L"deno.exe";
    return L"ffmpeg.exe";
}

std::wstring GetDisplayNameForCtlId(int ctlId) {
    if (ctlId == IDC_BTN_DEP_AVD) return L"AVD";
    if (ctlId == IDC_BTN_DEP_YTDLP) return L"yt-dlp";
    if (ctlId == IDC_BTN_DEP_DENO) return L"Deno";
    return L"FFmpeg";
}

} // namespace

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
    for (size_t i = 0; i < (std::max)(n1.size(), n2.size()); ++i) {
        int a = (i < n1.size()) ? n1[i] : 0;
        int b = (i < n2.size()) ? n2[i] : 0;
        if (a < b) return -1;
        if (a > b) return 1;
    }
    return 0;
}

static int CompareDateVersion(const std::wstring& v1, const std::wstring& v2) {
    return CompareSemver(v1, v2);
}

void DepItem::AppendLog(const std::wstring& line) {
    if (line.empty()) return;

    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t ts[32];
    swprintf_s(ts, L"[%02d:%02d:%02d] ", st.wHour, st.wMinute, st.wSecond);

    if (line == lastLogMessage && repeatCount > 0 && lastLineOffset < logOutput.size()) {
        repeatCount++;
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
        } else {
            logOutput = logOutput.substr(logOutput.size() - TARGET_LOG_SIZE);
        }
        // Reset dedup offset cleanly so archive header can never be overwritten
        lastLogMessage.clear();
        repeatCount = 0;
        lastLineOffset = logOutput.size();
    }
}

DepChecker::WorkerGuard::WorkerGuard(DepChecker* s) : self(s) {
    std::lock_guard<std::mutex> lock(self->m_workerMutex);
    self->m_activeWorkers++;
}

DepChecker::WorkerGuard::~WorkerGuard() {
    {
        std::lock_guard<std::mutex> lock(self->m_workerMutex);
        if (self->m_activeWorkers > 0) self->m_activeWorkers--;
    }
    self->m_workerCv.notify_all();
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
    Stop();
}

void DepChecker::Init(HWND hNotifyWnd, UINT notifyMsg, const std::wstring& appDir) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_hNotifyWnd = hNotifyWnd;
    m_notifyMsg = notifyMsg;
    m_appDir = appDir;
    m_shuttingDown = false;
}

void DepChecker::Stop() {
    m_shuttingDown = true;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_hNotifyWnd = NULL;
    }
    std::unique_lock<std::mutex> lock(m_workerMutex);
    m_workerCv.wait_for(lock, std::chrono::milliseconds(5000), [this]() { return m_activeWorkers == 0; });
}

void DepChecker::NotifyUi(WPARAM wp, LPARAM lp) {
    HWND hWnd = NULL;
    UINT msg = 0;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        hWnd = m_hNotifyWnd;
        msg = m_notifyMsg;
    }
    if (hWnd && msg && !m_shuttingDown.load()) {
        PostMessageW(hWnd, msg, wp, lp);
    }
}

DepItem* DepChecker::GetItemPtrLocked(int ctlId) {
    if (ctlId == IDC_BTN_DEP_AVD) return &m_avd;
    if (ctlId == IDC_BTN_DEP_YTDLP) return &m_ytDlp;
    if (ctlId == IDC_BTN_DEP_DENO) return &m_deno;
    return &m_ffmpeg;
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

DepItem DepChecker::GetByCtlId(int ctlId) {
    std::lock_guard<std::mutex> lock(m_mutex);
    return *GetItemPtrLocked(ctlId);
}

std::wstring DepChecker::GetLastUpdateOutput() {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_lastUpdateOutput;
}

std::wstring DepChecker::GetLastOpMessage(int ctlId) {
    std::lock_guard<std::mutex> lock(m_mutex);
    return GetItemPtrLocked(ctlId)->lastOpMessage;
}

std::wstring DepChecker::GetActiveInstallSummary() {
    std::lock_guard<std::mutex> lock(m_mutex);
    std::vector<std::wstring> active;
    auto checkOne = [&](const DepItem& it) {
        if (it.state == DepState::Updating) {
            std::wstring s = it.name;
            if (!it.updatePhase.empty()) s += L" (" + it.updatePhase + L")";
            active.push_back(s);
        }
    };
    checkOne(m_avd);
    checkOne(m_ytDlp);
    checkOne(m_deno);
    checkOne(m_ffmpeg);
    if (active.empty()) return L"";
    std::wstring res = L"⬇ Installing/Updating: ";
    for (size_t i = 0; i < active.size(); ++i) {
        if (i > 0) res += L", ";
        res += active[i];
    }
    return res;
}

bool DepChecker::IsChecking() const {
    return m_isChecking.load();
}

bool DepChecker::IsCheckingSingle(int ctlId) const {
    if (ctlId == IDC_BTN_DEP_AVD) return m_isCheckingAvd.load();
    if (ctlId == IDC_BTN_DEP_YTDLP) return m_isCheckingYtDlp.load();
    if (ctlId == IDC_BTN_DEP_DENO) return m_isCheckingDeno.load();
    return m_isCheckingFFmpeg.load();
}

bool DepChecker::IsUpdating() const {
    return m_isUpdatingAvd.load() || m_isUpdatingYtDlp.load() ||
           m_isUpdatingDeno.load() || m_isUpdatingFFmpeg.load() ||
           m_isAutoInstalling.load();
}

bool DepChecker::IsUpdatingComponent(int ctlId) const {
    if (ctlId == IDC_BTN_DEP_AVD) return m_isUpdatingAvd.load();
    if (ctlId == IDC_BTN_DEP_YTDLP) return m_isUpdatingYtDlp.load();
    if (ctlId == IDC_BTN_DEP_DENO) return m_isUpdatingDeno.load();
    return m_isUpdatingFFmpeg.load();
}

bool DepChecker::IsAutoInstalling() const {
    return m_isAutoInstalling.load();
}

std::wstring DepChecker::RunProcessGetOutput(const std::wstring& exePath, const std::wstring& args, DWORD timeoutMs, bool firstLineOnly, int* pExitCode, const std::wstring& appDir, const std::atomic<bool>* pCancelFlag) {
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
    std::vector<wchar_t> envBlock = Utils::BuildChildEnvironmentBlock(effectiveDir, effectiveDir + L"\\temp\\deno");

    BOOL created = CreateProcessW(
        NULL,
        cmdBuf.data(),
        NULL,
        NULL,
        TRUE,
        CREATE_UNICODE_ENVIRONMENT | CREATE_NO_WINDOW,
        envBlock.empty() ? NULL : envBlock.data(),
        effectiveDir.empty() ? NULL : effectiveDir.c_str(),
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
    bool cancelled = false;

    while (true) {
        if (pCancelFlag && pCancelFlag->load()) {
            cancelled = true;
            break;
        }

        DWORD bytesAvail = 0;
        if (!PeekNamedPipe(hReadPipe, NULL, 0, NULL, &bytesAvail, NULL)) {
            break;
        }

        if (bytesAvail > 0) {
            DWORD toRead = (std::min)((DWORD)(sizeof(buffer) - 1), bytesAvail);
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
                while (PeekNamedPipe(hReadPipe, NULL, 0, NULL, &bytesAvail, NULL) && bytesAvail > 0) {
                    DWORD toRead = (std::min)((DWORD)(sizeof(buffer) - 1), bytesAvail);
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

    if (timedOut || cancelled) {
        KillProcessTreeByPid(pi.dwProcessId);
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 1000);
        if (timedOut) {
            outStr += "\n[Error: Process timed out after " + std::to_string(timeoutMs / 1000) + " seconds]";
        } else {
            outStr += "\n[Error: Process cancelled]";
        }
    } else {
        WaitForSingleObject(pi.hProcess, 1000);
    }

    if (pExitCode) {
        DWORD dwExit = 0;
        GetExitCodeProcess(pi.hProcess, &dwExit);
        *pExitCode = (timedOut || cancelled) ? -1 : (int)dwExit;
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

    return Utils::Trim(Utf8ToWideDep(outStr));
}

bool DepChecker::IsTrustedDownloadUrl(const std::wstring& url) {
    if (url.empty() || url.length() > 4096) return false;

    URL_COMPONENTSW uc = { 0 };
    uc.dwStructSize = sizeof(uc);
    wchar_t hostBuf[256] = { 0 };
    uc.lpszHostName = hostBuf;
    uc.dwHostNameLength = 256;
    uc.dwUrlPathLength = (DWORD)-1;

    if (!WinHttpCrackUrl(url.c_str(), (DWORD)url.length(), 0, &uc)) {
        return false;
    }
    if (uc.nScheme != INTERNET_SCHEME_HTTPS) {
        return false;
    }

    std::wstring host = ToLowerWide(std::wstring(hostBuf, uc.dwHostNameLength));
    if (host.empty()) return false;

    if (host == L"github.com" || host == L"api.github.com") {
        return true;
    }
    const std::wstring ghSuffix = L".github.com";
    if (host.length() > ghSuffix.length() &&
        host.compare(host.length() - ghSuffix.length(), ghSuffix.length(), ghSuffix) == 0) {
        return true;
    }
    const std::wstring ghUserContent = L".githubusercontent.com";
    if (host.length() > ghUserContent.length() &&
        host.compare(host.length() - ghUserContent.length(), ghUserContent.length(), ghUserContent) == 0) {
        return true;
    }
    return false;
}

bool DepChecker::SelectReleaseAsset(int ctlId, const GitHubReleaseResult& release, GitHubAsset& outAsset) {
    outAsset = GitHubAsset{};
    if (release.assets.empty()) return false;

    if (ctlId == IDC_BTN_DEP_AVD) {
        for (const auto& a : release.assets) {
            if (ToLowerAscii(a.name) == "avd.exe" && !a.downloadUrl.empty()) {
                outAsset = a;
                return true;
            }
        }
        return false;
    }

    if (ctlId == IDC_BTN_DEP_YTDLP) {
        for (const auto& a : release.assets) {
            if (ToLowerAscii(a.name) == "yt-dlp.exe" && !a.downloadUrl.empty()) {
                outAsset = a;
                return true;
            }
        }
        return false;
    }

    if (ctlId == IDC_BTN_DEP_DENO) {
        // Exact Windows x64 archive: deno-x86_64-pc-windows-msvc.zip
        for (const auto& a : release.assets) {
            if (ToLowerAscii(a.name) == "deno-x86_64-pc-windows-msvc.zip" && !a.downloadUrl.empty()) {
                outAsset = a;
                return true;
            }
        }
        return false;
    }

    if (ctlId == IDC_BTN_DEP_FFMPEG) {
        // Preferred: ffmpeg-*-essentials_build.zip (smaller, self-contained static binaries, no DLL bloat)
        for (const auto& a : release.assets) {
            std::string low = ToLowerAscii(a.name);
            if (StartsWithInsensitive(low, "ffmpeg-") &&
                EndsWithInsensitive(low, ".zip") &&
                low.find("essentials_build") != std::string::npos &&
                low.find("shared") == std::string::npos &&
                !a.downloadUrl.empty()) {
                outAsset = a;
                return true;
            }
        }
        // Fallback: ffmpeg-*-full_build.zip (non-shared)
        for (const auto& a : release.assets) {
            std::string low = ToLowerAscii(a.name);
            if (StartsWithInsensitive(low, "ffmpeg-") &&
                EndsWithInsensitive(low, ".zip") &&
                low.find("full_build") != std::string::npos &&
                low.find("shared") == std::string::npos &&
                !a.downloadUrl.empty()) {
                outAsset = a;
                return true;
            }
        }
        return false;
    }

    return false;
}

std::wstring DepChecker::ResolveLocalInstallPath(const std::wstring& appDir, const Utils::ResolvedComponent& comp, const std::wstring& exeName) {
    std::wstring cleanApp = Utils::NormalizePath(appDir);
    if (cleanApp.empty()) return L"";

    // NEVER write to or modify a global system PATH location.
    // Only replace in-place if the existing binary is strictly inside AVD's own appDir.
    if (comp.inProgramFolder && !comp.programPath.empty() && Utils::IsPathInsideDirectory(comp.programPath, cleanApp)) {
        return comp.programPath;
    }

    // Missing OR found only in system PATH -> install local copy directly next to AVD.exe
    return cleanApp + L"\\" + exeName;
}

DepChecker::GitHubReleaseResult DepChecker::FetchGitHubLatestRelease(const std::wstring& repo, std::vector<std::wstring>* pLogLines, const std::atomic<bool>* pCancelFlag) {
    auto addLog = [&](const std::wstring& line) {
        if (pLogLines) pLogLines->push_back(line);
    };

    GitHubReleaseResult res;
    if (pCancelFlag && pCancelFlag->load()) {
        res.errorMessage = L"Cancelled";
        return res;
    }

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

    // Fail-fast network timeouts: Resolve (3s), Connect (4s), Send (3s), Receive (6s)
    WinHttpSetTimeouts(hSession, 3000, 4000, 3000, 6000);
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
    // Allow up to 1 MB so full release JSONs (e.g. denoland/deno ~100KB) are never truncated
    while (WinHttpQueryDataAvailable(hRequest, &bytesAvailable) && bytesAvailable > 0) {
        if (pCancelFlag && pCancelFlag->load()) break;
        std::vector<char> buffer(bytesAvailable + 1);
        DWORD bytesRead = 0;
        if (!WinHttpReadData(hRequest, buffer.data(), bytesAvailable, &bytesRead) || bytesRead == 0) {
            break;
        }
        response.append(buffer.data(), bytesRead);
        if (response.size() > 1048576) break;
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);

    if (statusCode == 200) {
        RelJson root;
        RelJsonParser parser(response);
        if (parser.Parse(root) && root.type == RelJson::Object) {
            const RelJson* pTag = root.Find("tag_name");
            if (pTag && pTag->type == RelJson::String && !pTag->strVal.empty()) {
                res.tagName = pTag->strVal;
                res.success = true;
            }
            const RelJson* pAssets = root.Find("assets");
            if (pAssets && pAssets->type == RelJson::Array) {
                for (const auto& a : pAssets->arrVal) {
                    if (a.type != RelJson::Object) continue;
                    const RelJson* pName = a.Find("name");
                    const RelJson* pUrl = a.Find("browser_download_url");
                    const RelJson* pSize = a.Find("size");
                    if (pName && pName->type == RelJson::String &&
                        pUrl && pUrl->type == RelJson::String &&
                        !pName->strVal.empty() && !pUrl->strVal.empty()) {
                        GitHubAsset asset;
                        asset.name = pName->strVal;
                        asset.downloadUrl = pUrl->strVal;
                        if (pSize && pSize->type == RelJson::Number && pSize->numVal > 0) {
                            asset.size = (unsigned long long)pSize->numVal;
                        }
                        res.assets.push_back(std::move(asset));
                    }
                }
            }
        }

        if (res.success) {
            addLog(L"Release tag verified: '" + Utf8ToWideDep(res.tagName) + L"' (" +
                   std::to_wstring(res.assets.size()) + L" assets, " + std::to_wstring(response.size()) + L" bytes)");
            return res;
        }

        res.errorMessage = L"GitHub returned HTTP 200, but no 'tag_name' field was found in release JSON.";
        addLog(L"⚠ " + res.errorMessage);
        return res;
    }

    if (statusCode == 403) {
        addLog(L"GitHub API rate limit reached (HTTP 403). Trying direct GitHub releases/latest redirect fallback...");
        if (FetchGitHubReleaseViaRedirectFallback(repo, res, pLogLines, pCancelFlag)) {
            return res;
        }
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
    auto res = FetchGitHubLatestRelease(repo, nullptr, nullptr);
    return res.success ? res.tagName : "";
}

bool DepChecker::DownloadFileSecure(const std::wstring& url,
                                    const std::wstring& destPath,
                                    unsigned long long expectedSize,
                                    const std::function<void(unsigned long long, unsigned long long)>& onProgress,
                                    std::wstring& outError,
                                    std::vector<std::wstring>* pLogs) {
    auto addLog = [&](const std::wstring& line) {
        if (pLogs) pLogs->push_back(line);
    };

    std::wstring currentUrl = url;
    HINTERNET hSession = WinHttpOpen(L"AVD-Client/1.0",
                                     WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                     WINHTTP_NO_PROXY_NAME,
                                     WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) {
        outError = L"Failed to initialize WinHTTP session (error " + std::to_wstring(GetLastError()) + L")";
        return false;
    }
    WinHttpSetTimeouts(hSession, 5000, 10000, 10000, 20000);

    HINTERNET hConnect = NULL;
    HINTERNET hRequest = NULL;
    bool got200 = false;
    unsigned long long totalBytes = expectedSize;

    for (int hop = 0; hop < 8; ++hop) {
        if (m_shuttingDown.load()) {
            outError = L"Download cancelled (application closing).";
            break;
        }
        if (!IsTrustedDownloadUrl(currentUrl)) {
            outError = L"Blocked untrusted download URL (only official HTTPS GitHub release hosts are allowed): " + currentUrl;
            break;
        }

        URL_COMPONENTSW uc = { 0 };
        uc.dwStructSize = sizeof(uc);
        wchar_t hostBuf[256] = { 0 };
        std::vector<wchar_t> pathBuf(currentUrl.length() + 16, L'\0');
        std::vector<wchar_t> extraBuf(currentUrl.length() + 16, L'\0');
        uc.lpszHostName = hostBuf;
        uc.dwHostNameLength = 256;
        uc.lpszUrlPath = pathBuf.data();
        uc.dwUrlPathLength = (DWORD)pathBuf.size();
        uc.lpszExtraInfo = extraBuf.data();
        uc.dwExtraInfoLength = (DWORD)extraBuf.size();

        if (!WinHttpCrackUrl(currentUrl.c_str(), (DWORD)currentUrl.length(), 0, &uc)) {
            outError = L"Invalid download URL format.";
            break;
        }

        std::wstring host(hostBuf, uc.dwHostNameLength);
        std::wstring reqPath(uc.lpszUrlPath, uc.dwUrlPathLength);
        if (uc.dwExtraInfoLength > 0) {
            reqPath.append(uc.lpszExtraInfo, uc.dwExtraInfoLength);
        }
        if (reqPath.empty()) reqPath = L"/";

        if (hRequest) { WinHttpCloseHandle(hRequest); hRequest = NULL; }
        if (hConnect) { WinHttpCloseHandle(hConnect); hConnect = NULL; }

        hConnect = WinHttpConnect(hSession, host.c_str(), uc.nPort ? uc.nPort : INTERNET_DEFAULT_HTTPS_PORT, 0);
        if (!hConnect) {
            outError = L"Failed to connect to " + host + L" (WinHTTP error " + std::to_wstring(GetLastError()) + L")";
            break;
        }

        hRequest = WinHttpOpenRequest(hConnect, L"GET", reqPath.c_str(),
                                      NULL, WINHTTP_NO_REFERER,
                                      WINHTTP_DEFAULT_ACCEPT_TYPES,
                                      WINHTTP_FLAG_SECURE);
        if (!hRequest) {
            outError = L"Failed to open HTTP download request (error " + std::to_wstring(GetLastError()) + L")";
            break;
        }

        // Handle redirects manually so EVERY redirect hop is validated against IsTrustedDownloadUrl
        DWORD disableRedirects = WINHTTP_DISABLE_REDIRECTS;
        WinHttpSetOption(hRequest, WINHTTP_OPTION_DISABLE_FEATURE, &disableRedirects, sizeof(disableRedirects));
        WinHttpAddRequestHeaders(hRequest, L"User-Agent: AVD-Downloader\r\n", (DWORD)-1,
                                 WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);

        if (!WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
            !WinHttpReceiveResponse(hRequest, NULL)) {
            DWORD err = GetLastError();
            if (err == ERROR_WINHTTP_TIMEOUT) {
                outError = L"Download timed out while contacting " + host;
            } else if (err == ERROR_WINHTTP_NAME_NOT_RESOLVED) {
                outError = L"DNS resolution failed for " + host + L" (no internet connection)";
            } else {
                outError = L"Network error downloading from " + host + L" (WinHTTP error " + std::to_wstring(err) + L")";
            }
            break;
        }

        DWORD statusCode = 0;
        DWORD scSize = sizeof(statusCode);
        WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &scSize, WINHTTP_NO_HEADER_INDEX);

        if (statusCode == 301 || statusCode == 302 || statusCode == 303 || statusCode == 307 || statusCode == 308) {
            DWORD locBytes = 0;
            WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX,
                                NULL, &locBytes, WINHTTP_NO_HEADER_INDEX);
            if (locBytes == 0) {
                outError = L"Redirect response missing Location header (HTTP " + std::to_wstring(statusCode) + L")";
                break;
            }
            std::vector<wchar_t> locBuf(locBytes / sizeof(wchar_t) + 2, L'\0');
            if (!WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX,
                                     locBuf.data(), &locBytes, WINHTTP_NO_HEADER_INDEX)) {
                outError = L"Failed to read redirect Location header.";
                break;
            }
            currentUrl = std::wstring(locBuf.data());
            continue;
        }

        if (statusCode != 200) {
            outError = L"Download server returned HTTP " + std::to_wstring(statusCode);
            break;
        }

        wchar_t clBuf[64] = { 0 };
        DWORD clBytes = sizeof(clBuf);
        if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX,
                                clBuf, &clBytes, WINHTTP_NO_HEADER_INDEX)) {
            try {
                unsigned long long cl = std::stoull(clBuf);
                if (cl > 0) totalBytes = cl;
            } catch (...) {}
        }

        got200 = true;
        break;
    }

    if (!got200) {
        if (outError.empty()) outError = L"Too many HTTP redirects while downloading asset.";
        if (hRequest) WinHttpCloseHandle(hRequest);
        if (hConnect) WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return false;
    }

    Utils::EnsureDirectoryExists(Utils::GetParentDir(destPath));
    HANDLE hFile = CreateFileW(destPath.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile == INVALID_HANDLE_VALUE) {
        DWORD err = GetLastError();
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        outError = L"Cannot create staging file (Win32 error " + std::to_wstring(err) + L"). Check folder permissions.";
        return false;
    }

    std::vector<char> chunk(65536);
    unsigned long long downloaded = 0;
    DWORD lastReportTick = 0;
    int lastReportPct = -1;
    bool writeOk = true;

    while (true) {
        if (m_shuttingDown.load()) {
            outError = L"Download cancelled (application closing).";
            writeOk = false;
            break;
        }

        DWORD bytesRead = 0;
        if (!WinHttpReadData(hRequest, chunk.data(), (DWORD)chunk.size(), &bytesRead)) {
            DWORD err = GetLastError();
            outError = L"Connection interrupted during download (WinHTTP error " + std::to_wstring(err) + L")";
            writeOk = false;
            break;
        }
        if (bytesRead == 0) {
            break; // Clean EOF
        }

        DWORD written = 0;
        if (!WriteFile(hFile, chunk.data(), bytesRead, &written, NULL) || written != bytesRead) {
            DWORD err = GetLastError();
            outError = L"Disk write error while saving download (Win32 error " + std::to_wstring(err) + L")";
            writeOk = false;
            break;
        }
        downloaded += written;

        if (onProgress) {
            DWORD now = GetTickCount();
            int pct = (totalBytes > 0) ? (int)((downloaded * 100ULL) / totalBytes) : -1;
            if (pct > 100) pct = 100;
            if ((now - lastReportTick) >= 200 || (pct >= 0 && pct != lastReportPct && (pct - lastReportPct) >= 2)) {
                lastReportTick = now;
                lastReportPct = pct;
                onProgress(downloaded, totalBytes);
            }
        }
    }

    FlushFileBuffers(hFile);
    CloseHandle(hFile);
    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);

    if (!writeOk) {
        DeleteFileW(destPath.c_str());
        return false;
    }

    if (downloaded < 4096) {
        DeleteFileW(destPath.c_str());
        outError = L"Downloaded file is unexpectedly small (" + std::to_wstring(downloaded) + L" bytes).";
        return false;
    }

    if (totalBytes > 0 && downloaded != totalBytes) {
        DeleteFileW(destPath.c_str());
        outError = L"Incomplete download: received " + std::to_wstring(downloaded) + L" of " + std::to_wstring(totalBytes) + L" bytes.";
        return false;
    }

    if (onProgress) {
        onProgress(downloaded, totalBytes > 0 ? totalBytes : downloaded);
    }
    addLog(L"Download verified: " + Utils::FormatFileSize(downloaded));
    return true;
}

bool DepChecker::ExtractZipArchive(const std::wstring& zipPath, const std::wstring& destDir, std::wstring& outError, std::vector<std::wstring>* pLogs, const std::atomic<bool>* pCancelFlag) {
    auto addLog = [&](const std::wstring& line) {
        if (pLogs) pLogs->push_back(line);
    };

    if (!Utils::ValidateZipFile(zipPath)) {
        outError = L"Downloaded archive is corrupted or not a valid ZIP file.";
        return false;
    }

    Utils::EnsureDirectoryExists(destDir);

    // Primary: Built-in Windows 10/11 bsdtar (native C speed, zero .NET overhead)
    wchar_t sysDirBuf[MAX_PATH] = { 0 };
    UINT sysLen = GetSystemDirectoryW(sysDirBuf, MAX_PATH);
    std::wstring sysDir = (sysLen > 0 && sysLen < MAX_PATH) ? std::wstring(sysDirBuf) : L"C:\\Windows\\System32";
    std::wstring tarExe = sysDir + L"\\tar.exe";

    if (Utils::FileExists(tarExe)) {
        addLog(L"Extracting archive using native Windows tar.exe...");
        int exitCode = -1;
        std::wstring tarArgs = L"-xf \"" + zipPath + L"\" -C \"" + destDir + L"\"";
        std::wstring out = RunProcessGetOutput(tarExe, tarArgs, 120000, false, &exitCode, destDir, pCancelFlag);
        if (exitCode == 0) {
            addLog(L"Archive extracted cleanly.");
            return true;
        }
        addLog(L"tar.exe extraction failed (exit " + std::to_wstring(exitCode) + L"), falling back to PowerShell Expand-Archive...");
    }

    // Fallback: PowerShell Expand-Archive (single-quoted literal paths prevent command injection)
    std::wstring psExe = sysDir + L"\\WindowsPowerShell\\v1.0\\powershell.exe";
    if (!Utils::FileExists(psExe)) {
        outError = L"No ZIP extraction tool available (neither tar.exe nor powershell.exe found).";
        return false;
    }

    auto escapePsSingleQuote = [](const std::wstring& s) {
        std::wstring r;
        r.reserve(s.size() + 8);
        for (wchar_t c : s) {
            if (c == L'\'') r += L"''";
            else r.push_back(c);
        }
        return r;
    };

    std::wstring psCmd = L"-NoProfile -NonInteractive -ExecutionPolicy Bypass -Command \"Expand-Archive -LiteralPath '" +
                         escapePsSingleQuote(zipPath) + L"' -DestinationPath '" +
                         escapePsSingleQuote(destDir) + L"' -Force\"";

    int exitCode = -1;
    std::wstring out = RunProcessGetOutput(psExe, psCmd, 180000, false, &exitCode, destDir, pCancelFlag);
    if (exitCode != 0) {
        outError = L"Failed to extract ZIP archive (exit code " + std::to_wstring(exitCode) + L")" +
                   (out.empty() ? L"" : (L": " + out));
        return false;
    }

    addLog(L"Archive extracted cleanly via PowerShell.");
    return true;
}

bool DepChecker::FindFileRecursive(const std::wstring& dir, const std::wstring& fileName, std::wstring& outPath) {
    outPath.clear();
    if (dir.empty() || !Utils::DirectoryExists(dir)) return false;

    std::wstring searchPattern = dir + L"\\*";
    WIN32_FIND_DATAW fd;
    HANDLE hFind = FindFirstFileW(searchPattern.c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) return false;

    std::vector<std::wstring> subDirs;
    bool found = false;

    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        std::wstring entry = dir + L"\\" + fd.cFileName;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
                subDirs.push_back(entry);
            }
        } else if (_wcsicmp(fd.cFileName, fileName.c_str()) == 0) {
            outPath = entry;
            found = true;
            break;
        }
    } while (FindNextFileW(hFind, &fd));

    FindClose(hFind);
    if (found) return true;

    for (const auto& sub : subDirs) {
        if (FindFileRecursive(sub, fileName, outPath)) {
            return true;
        }
    }
    return false;
}

bool DepChecker::AtomicReplaceLocalBinary(const std::wstring& stagedExe, const std::wstring& targetPath, const std::wstring& appDir, bool requireX64, bool keepOldBackup, std::wstring& outError) {
    // HARD INVARIANT: Never write outside AVD's own application directory (global PATH protection)
    if (!Utils::IsPathInsideDirectory(targetPath, appDir)) {
        outError = L"Refused to modify file outside AVD application directory (system PATH protection): " + targetPath;
        return false;
    }

    if (!Utils::ValidatePEExecutable(stagedExe, requireX64)) {
        outError = L"Downloaded binary failed Windows executable (PE) validation.";
        return false;
    }

    Utils::EnsureDirectoryExists(Utils::GetParentDir(targetPath));

    std::wstring backupPath = targetPath + L".old";
    if (Utils::FileExists(backupPath)) {
        SetFileAttributesW(backupPath.c_str(), FILE_ATTRIBUTE_NORMAL);
        DeleteFileW(backupPath.c_str());
    }

    bool hadExisting = Utils::FileExists(targetPath);
    if (hadExisting) {
        if (!MoveFileExW(targetPath.c_str(), backupPath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            DWORD err = GetLastError();
            if (err == ERROR_ACCESS_DENIED || err == ERROR_SHARING_VIOLATION) {
                outError = L"Target file is locked or permission denied (error " + std::to_wstring(err) +
                           L"). Ensure no downloads are active and AVD has write access to its folder.";
            } else {
                outError = L"Failed to stage existing binary backup (Win32 error " + std::to_wstring(err) + L").";
            }
            return false;
        }
    }

    if (!MoveFileExW(stagedExe.c_str(), targetPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED)) {
        DWORD err = GetLastError();
        // Roll back previous binary cleanly
        if (hadExisting) {
            MoveFileExW(backupPath.c_str(), targetPath.c_str(), MOVEFILE_REPLACE_EXISTING);
        }
        outError = L"Failed to install new binary into place (Win32 error " + std::to_wstring(err) + L"). Previous binary preserved.";
        return false;
    }

    if (hadExisting && !keepOldBackup) {
        DeleteFileW(backupPath.c_str());
    }

    return true;
}

void DepChecker::CheckLocalAvd() {
    std::wstring appDirCopy;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        appDirCopy = m_appDir;
    }

    std::wstring exePath = Utils::GetCurrentExePath();
    if (exePath.empty()) exePath = appDirCopy + L"\\AVD.exe";

    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_isUpdatingAvd.load()) return;

    m_avd.inProgramFolder = true;
    m_avd.isSubfolder = false;
    m_avd.inSystemPath = false;
    m_avd.hasBoth = false;
    m_avd.candidateCount = 1;
    m_avd.parentDir = appDirCopy;
    m_avd.localPath = exePath;
    m_avd.localVersion = AVD_VERSION_WSTR;
    m_avd.locationDesc = L"• Location: " + exePath + L" [Running Application]";
    m_avd.updateProgress = -1;
    m_avd.updatePhase.clear();

    if (!m_avd.latestVersion.empty() && CompareSemver(m_avd.localVersion, m_avd.latestVersion) < 0) {
        m_avd.state = DepState::Outdated;
        m_avd.badgeText = L"AVD: New " + m_avd.latestVersion;
        m_avd.tooltipText = L"AVD: Update Available! (v" + m_avd.localVersion + L" -> v" + m_avd.latestVersion + L")\n"
                            L"• Status: Yellow (New GitHub release available)\n"
                            + m_avd.locationDesc + L"\n"
                            L"• Click this badge to update AVD automatically.";
    } else {
        m_avd.state = DepState::Latest;
        m_avd.badgeText = L"AVD: v" AVD_VERSION_WSTR;
        m_avd.tooltipText = L"AVD - Advanced Video Downloader (v" AVD_VERSION_WSTR L")\n"
                            L"• Status: Ready\n"
                            + m_avd.locationDesc + L"\n"
                            L"• Click to view version info and check GitHub releases.";
    }
    m_avd.AppendLog(L"Current application binary: " + exePath + L" (Version: " AVD_VERSION_WSTR L")");
}

void DepChecker::CheckLocalYtDlp() {
    std::wstring appDirCopy;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        appDirCopy = m_appDir;
    }

    auto comp = Utils::ResolveComponent(appDirCopy, L"yt-dlp.exe");
    std::wstring outVer;
    if (comp.found) {
        outVer = RunProcessGetOutput(comp.path, L"--version", 3000, true, nullptr, appDirCopy, &m_shuttingDown);
        if (outVer.empty()) outVer = L"Installed";
    }

    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_isUpdatingYtDlp.load()) return;

    m_ytDlp.inProgramFolder = comp.inProgramFolder;
    m_ytDlp.isSubfolder = comp.isSubfolder;
    m_ytDlp.inSystemPath = comp.inSystemPath;
    m_ytDlp.hasBoth = comp.hasBoth;
    m_ytDlp.candidateCount = comp.candidateCount;
    m_ytDlp.parentDir = comp.parentDir;
    m_ytDlp.updateProgress = -1;
    m_ytDlp.updatePhase.clear();

    if (!comp.found) {
        m_ytDlp.localPath = L"";
        m_ytDlp.localVersion = L"";
        m_ytDlp.locationDesc = L"(Not found in program folder or system PATH)";
        m_ytDlp.state = DepState::Missing;
        m_ytDlp.badgeText = L"yt-dlp: Missing!";
        m_ytDlp.tooltipText = L"yt-dlp: Missing (Required!)\n"
                              L"• Status: Red (Not installed)\n"
                              L"• Checked program folder and system PATH (neither found).\n"
                              L"• Click this button to install yt-dlp.exe locally next to AVD.exe.";
        m_ytDlp.AppendLog(L"Local binary check: yt-dlp.exe NOT FOUND in program folder or system PATH.");
        return;
    }

    m_ytDlp.localPath = comp.path;
    m_ytDlp.localVersion = outVer;
    m_ytDlp.locationDesc = FormatComponentLocation(comp);

    if (!m_ytDlp.latestVersion.empty() && CompareDateVersion(m_ytDlp.localVersion, m_ytDlp.latestVersion) < 0) {
        m_ytDlp.state = DepState::Outdated;
        m_ytDlp.badgeText = L"yt-dlp: New " + m_ytDlp.latestVersion;
        m_ytDlp.tooltipText = L"yt-dlp: Update Available! (" + m_ytDlp.localVersion + L" -> " + m_ytDlp.latestVersion + L")\n"
                              L"• Status: Yellow (Newer version available)\n"
                              + m_ytDlp.locationDesc + L"\n"
                              + (comp.inProgramFolder
                                 ? L"• Click this button to update AVD's local yt-dlp.exe."
                                 : L"• Click to install newest yt-dlp.exe next to AVD.exe (system PATH untouched).");
    } else {
        m_ytDlp.state = DepState::Latest;
        m_ytDlp.badgeText = L"yt-dlp: " + m_ytDlp.localVersion;
        m_ytDlp.tooltipText = L"yt-dlp: Installed (" + m_ytDlp.localVersion + L")\n"
                              L"• Status: Ready (Core downloader engine)\n"
                              + m_ytDlp.locationDesc + L"\n"
                              L"• Click this button to view details or check for updates.";
    }
    m_ytDlp.AppendLog(L"Local binary found: " + comp.path + L" (Version: " + m_ytDlp.localVersion + L")");
}

void DepChecker::CheckLocalDeno() {
    std::wstring appDirCopy;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        appDirCopy = m_appDir;
    }

    auto comp = Utils::ResolveComponent(appDirCopy, L"deno.exe");
    std::wstring ver;
    if (comp.found) {
        std::wstring out = RunProcessGetOutput(comp.path, L"--version", 3000, true, nullptr, appDirCopy, &m_shuttingDown);
        ver = out;
        if (ver.rfind(L"deno ", 0) == 0) {
            ver = ver.substr(5);
            size_t sp = ver.find(L' ');
            if (sp != std::wstring::npos) ver = ver.substr(0, sp);
        }
        if (ver.empty()) ver = L"Installed";
    }

    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_isUpdatingDeno.load()) return;

    m_deno.inProgramFolder = comp.inProgramFolder;
    m_deno.isSubfolder = comp.isSubfolder;
    m_deno.inSystemPath = comp.inSystemPath;
    m_deno.hasBoth = comp.hasBoth;
    m_deno.candidateCount = comp.candidateCount;
    m_deno.parentDir = comp.parentDir;
    m_deno.updateProgress = -1;
    m_deno.updatePhase.clear();

    if (!comp.found) {
        m_deno.localPath = L"";
        m_deno.localVersion = L"";
        m_deno.locationDesc = L"(Not found in program folder or system PATH)";
        m_deno.state = DepState::Missing;
        m_deno.badgeText = L"Deno: Missing!";
        m_deno.tooltipText = L"Deno: Missing (Required for YouTube)\n"
                             L"• Status: Red (Not installed)\n"
                             L"• Checked program folder and system PATH (neither found).\n"
                             L"• Click this button to install deno.exe locally next to AVD.exe.";
        m_deno.AppendLog(L"Local binary check: deno.exe NOT FOUND in program folder or system PATH.");
        return;
    }

    m_deno.localPath = comp.path;
    m_deno.localVersion = ver;
    m_deno.locationDesc = FormatComponentLocation(comp);

    if (!m_deno.latestVersion.empty() && CompareSemver(m_deno.localVersion, m_deno.latestVersion) < 0) {
        m_deno.state = DepState::Outdated;
        m_deno.badgeText = L"Deno: New " + m_deno.latestVersion;
        m_deno.tooltipText = L"Deno: Update Available! (" + m_deno.localVersion + L" -> " + m_deno.latestVersion + L")\n"
                             L"• Status: Yellow (Newer version available)\n"
                             + m_deno.locationDesc + L"\n"
                             + (comp.inProgramFolder
                                ? L"• Click this button to update AVD's local deno.exe."
                                : L"• Click to install newest deno.exe next to AVD.exe (system PATH untouched).");
    } else {
        m_deno.state = DepState::Latest;
        m_deno.badgeText = L"Deno: " + ver;
        m_deno.tooltipText = L"Deno: Installed (" + ver + L")\n"
                             L"• Status: Ready (JavaScript solver for YouTube)\n"
                             + m_deno.locationDesc + L"\n"
                             L"• Click this button to view details.";
    }
    m_deno.AppendLog(L"Local binary found: " + comp.path + L" (Version: " + ver + L")");
}

void DepChecker::CheckLocalFFmpeg() {
    std::wstring appDirCopy;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        appDirCopy = m_appDir;
    }

    auto comp = Utils::ResolveComponent(appDirCopy, L"ffmpeg.exe");
    std::wstring ver;
    if (comp.found) {
        std::wstring out = RunProcessGetOutput(comp.path, L"-version", 3000, true, nullptr, appDirCopy, &m_shuttingDown);
        ver = out;
        size_t vpos = ver.find(L"version ");
        if (vpos != std::wstring::npos) {
            ver = ver.substr(vpos + 8);
            size_t dash = ver.find_first_of(L"- ");
            if (dash != std::wstring::npos) ver = ver.substr(0, dash);
        }
        if (ver.empty()) ver = L"Installed";
    }

    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_isUpdatingFFmpeg.load()) return;

    m_ffmpeg.inProgramFolder = comp.inProgramFolder;
    m_ffmpeg.isSubfolder = comp.isSubfolder;
    m_ffmpeg.inSystemPath = comp.inSystemPath;
    m_ffmpeg.hasBoth = comp.hasBoth;
    m_ffmpeg.candidateCount = comp.candidateCount;
    m_ffmpeg.parentDir = comp.parentDir;
    m_ffmpeg.updateProgress = -1;
    m_ffmpeg.updatePhase.clear();

    if (!comp.found) {
        m_ffmpeg.localPath = L"";
        m_ffmpeg.localVersion = L"";
        m_ffmpeg.locationDesc = L"(Not found in program folder or system PATH)";
        m_ffmpeg.state = DepState::Missing;
        m_ffmpeg.badgeText = L"FFmpeg: Missing!";
        m_ffmpeg.tooltipText = L"FFmpeg: Missing in system / folder\n"
                               L"• Status: Red (Not installed)\n"
                               L"• Checked program folder and system PATH (neither found).\n"
                               L"• Click this button to install ffmpeg.exe locally next to AVD.exe.";
        m_ffmpeg.AppendLog(L"Local binary check: ffmpeg.exe NOT FOUND in program folder or system PATH.");
        return;
    }

    m_ffmpeg.localPath = comp.path;
    m_ffmpeg.localVersion = ver;
    m_ffmpeg.locationDesc = FormatComponentLocation(comp);

    if (!m_ffmpeg.latestVersion.empty() && CompareSemver(m_ffmpeg.localVersion, m_ffmpeg.latestVersion) < 0) {
        m_ffmpeg.state = DepState::Outdated;
        m_ffmpeg.badgeText = L"FFmpeg: New " + m_ffmpeg.latestVersion;
        m_ffmpeg.tooltipText = L"FFmpeg: Update Available (" + m_ffmpeg.localVersion + L" -> " + m_ffmpeg.latestVersion + L")\n"
                               L"• Status: Yellow (Newer version available)\n"
                               + m_ffmpeg.locationDesc + L"\n"
                               + (comp.inProgramFolder
                                  ? L"• Click this button to update AVD's local ffmpeg.exe."
                                  : L"• Click to install newest ffmpeg.exe next to AVD.exe (system PATH untouched).");
    } else {
        m_ffmpeg.state = DepState::Latest;
        m_ffmpeg.badgeText = L"FFmpeg: " + ver;
        m_ffmpeg.tooltipText = L"FFmpeg: Installed (" + ver + L")\n"
                               L"• Status: Ready (Stream muxer & audio converter)\n"
                               + m_ffmpeg.locationDesc + L"\n"
                               L"• Click this button to view details.";
    }
    m_ffmpeg.AppendLog(L"Local binary found: " + comp.path + L" (Version: " + ver + L")");
}

void DepChecker::CheckLocalAll() {
    CheckLocalAvd();
    CheckLocalYtDlp();
    CheckLocalDeno();
    CheckLocalFFmpeg();
}

void DepChecker::CheckOnlineAvd() {
    std::vector<std::wstring> logs;
    logs.push_back(L"Starting online release check for AVD...");
    auto resA = FetchGitHubLatestRelease(L"AnarogTheDragon/Advanced-Video-Downloader", &logs, &m_shuttingDown);
    GitHubAsset asset;
    bool hasAsset = resA.success && SelectReleaseAsset(IDC_BTN_DEP_AVD, resA, asset);
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (const auto& line : logs) m_avd.AppendLog(line);
        m_avd.lastCheckTime = GetTickCount();
        if (resA.success) {
            m_avd.lastCheckError.clear();
            std::string aTag = resA.tagName;
            if (!aTag.empty() && (aTag[0] == 'v' || aTag[0] == 'V')) aTag = aTag.substr(1);
            std::wstring wATag = Utf8ToWideDep(aTag);
            m_avd.latestVersion = wATag;
            if (hasAsset) {
                m_avd.latestAssetName = Utf8ToWideDep(asset.name);
                m_avd.latestAssetUrl = Utf8ToWideDep(asset.downloadUrl);
                m_avd.latestAssetSize = asset.size;
            }
            if (!m_isUpdatingAvd.load()) {
                if (CompareSemver(m_avd.localVersion, wATag) < 0) {
                    m_avd.state = DepState::Outdated;
                    m_avd.badgeText = L"AVD: New " + wATag;
                    m_avd.tooltipText = L"AVD: Update Available! (v" + m_avd.localVersion + L" -> v" + wATag + L")\n"
                                        L"• Status: Yellow (New GitHub release available)\n"
                                        + m_avd.locationDesc + L"\n"
                                        L"• Click this badge to update AVD automatically.";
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
            }
        } else {
            m_avd.lastCheckError = resA.errorMessage;
            m_avd.AppendLog(L"Check completed with error: " + resA.errorMessage);
            if (!m_isUpdatingAvd.load()) {
                m_avd.tooltipText = L"AVD - Advanced Video Downloader (v" + m_avd.localVersion + L")\n"
                                    L"• Status: Ready\n"
                                    + m_avd.locationDesc + L"\n"
                                    L"• ⚠ Online check failed: " + resA.errorMessage + L"\n"
                                    L"• Click to view details or retry.";
            }
        }
    }
}

void DepChecker::CheckOnlineYtDlp() {
    std::vector<std::wstring> logs;
    logs.push_back(L"Starting online update check for yt-dlp...");
    auto resY = FetchGitHubLatestRelease(L"yt-dlp/yt-dlp", &logs, &m_shuttingDown);
    GitHubAsset asset;
    bool hasAsset = resY.success && SelectReleaseAsset(IDC_BTN_DEP_YTDLP, resY, asset);
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (const auto& line : logs) m_ytDlp.AppendLog(line);
        m_ytDlp.lastCheckTime = GetTickCount();
        if (resY.success) {
            m_ytDlp.lastCheckError.clear();
            std::wstring wYTag = Utf8ToWideDep(resY.tagName);
            m_ytDlp.latestVersion = wYTag;
            if (hasAsset) {
                m_ytDlp.latestAssetName = Utf8ToWideDep(asset.name);
                m_ytDlp.latestAssetUrl = Utf8ToWideDep(asset.downloadUrl);
                m_ytDlp.latestAssetSize = asset.size;
            }
            if (m_ytDlp.state != DepState::Missing && !m_isUpdatingYtDlp.load()) {
                std::wstring locInfo = m_ytDlp.locationDesc;
                if (CompareDateVersion(m_ytDlp.localVersion, wYTag) < 0) {
                    m_ytDlp.state = DepState::Outdated;
                    m_ytDlp.badgeText = L"yt-dlp: New " + wYTag;
                    m_ytDlp.tooltipText = L"yt-dlp: Update Available! (" + m_ytDlp.localVersion + L" -> " + wYTag + L")\n"
                                          L"• Status: Yellow (Newer version available)\n"
                                          + locInfo + L"\n"
                                          + (m_ytDlp.inProgramFolder
                                             ? L"• Click this button to update AVD's local yt-dlp.exe."
                                             : L"• Click to install newest yt-dlp.exe locally next to AVD.exe (system PATH untouched).");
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
            if (m_ytDlp.state != DepState::Missing && !m_isUpdatingYtDlp.load()) {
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
    auto resD = FetchGitHubLatestRelease(L"denoland/deno", &logs, &m_shuttingDown);
    GitHubAsset asset;
    bool hasAsset = resD.success && SelectReleaseAsset(IDC_BTN_DEP_DENO, resD, asset);
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (const auto& line : logs) m_deno.AppendLog(line);
        m_deno.lastCheckTime = GetTickCount();
        if (resD.success) {
            m_deno.lastCheckError.clear();
            std::string dTag = resD.tagName;
            if (!dTag.empty() && (dTag[0] == 'v' || dTag[0] == 'V')) dTag = dTag.substr(1);
            std::wstring wDTag = Utf8ToWideDep(dTag);
            m_deno.latestVersion = wDTag;
            if (hasAsset) {
                m_deno.latestAssetName = Utf8ToWideDep(asset.name);
                m_deno.latestAssetUrl = Utf8ToWideDep(asset.downloadUrl);
                m_deno.latestAssetSize = asset.size;
            }
            if (m_deno.state != DepState::Missing && !m_isUpdatingDeno.load()) {
                std::wstring locInfo = m_deno.locationDesc;
                if (CompareSemver(m_deno.localVersion, wDTag) < 0) {
                    m_deno.state = DepState::Outdated;
                    m_deno.badgeText = L"Deno: New " + wDTag;
                    m_deno.tooltipText = L"Deno: Update Available! (" + m_deno.localVersion + L" -> " + wDTag + L")\n"
                                          L"• Status: Yellow (Newer version available)\n"
                                          + locInfo + L"\n"
                                          + (m_deno.inProgramFolder
                                             ? L"• Click this button to update AVD's local deno.exe."
                                             : L"• Click to install newest deno.exe locally next to AVD.exe (system PATH untouched).");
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
            if (m_deno.state != DepState::Missing && !m_isUpdatingDeno.load()) {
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
    auto resF = FetchGitHubLatestRelease(L"GyanD/codexffmpeg", &logs, &m_shuttingDown);
    GitHubAsset asset;
    bool hasAsset = resF.success && SelectReleaseAsset(IDC_BTN_DEP_FFMPEG, resF, asset);
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (const auto& line : logs) m_ffmpeg.AppendLog(line);
        m_ffmpeg.lastCheckTime = GetTickCount();
        if (resF.success) {
            m_ffmpeg.lastCheckError.clear();
            std::string fTag = resF.tagName;
            if (!fTag.empty() && (fTag[0] == 'v' || fTag[0] == 'V')) fTag = fTag.substr(1);
            std::wstring wFTag = Utf8ToWideDep(fTag);
            m_ffmpeg.latestVersion = wFTag;
            if (hasAsset) {
                m_ffmpeg.latestAssetName = Utf8ToWideDep(asset.name);
                m_ffmpeg.latestAssetUrl = Utf8ToWideDep(asset.downloadUrl);
                m_ffmpeg.latestAssetSize = asset.size;
            }
            if (m_ffmpeg.state != DepState::Missing && !m_isUpdatingFFmpeg.load()) {
                std::wstring locInfo = m_ffmpeg.locationDesc;
                if (CompareSemver(m_ffmpeg.localVersion, wFTag) < 0) {
                    m_ffmpeg.state = DepState::Outdated;
                    m_ffmpeg.badgeText = L"FFmpeg: New " + wFTag;
                    m_ffmpeg.tooltipText = L"FFmpeg: Update Available (" + m_ffmpeg.localVersion + L" -> " + wFTag + L")\n"
                                           L"• Status: Yellow (Newer version available)\n"
                                           + locInfo + L"\n"
                                           + (m_ffmpeg.inProgramFolder
                                              ? L"• Click this button to update AVD's local ffmpeg.exe."
                                              : L"• Click to install newest ffmpeg.exe locally next to AVD.exe (system PATH untouched).");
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
            if (m_ffmpeg.state != DepState::Missing && !m_isUpdatingFFmpeg.load()) {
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
    if (m_shuttingDown.load()) return;
    if (m_isChecking.exchange(true)) return;

    std::thread([this, allowOnline, hExtraNotifyWnd]() {
        WorkerGuard wg(this);

        // Step 1: Local checks (instant, zero network traffic, MITM-safe)
        CheckLocalAll();
        if (!allowOnline) {
            m_isChecking = false;
        }
        NotifyUi(0, 0);
        if (hExtraNotifyWnd && IsWindow(hExtraNotifyWnd) && !m_shuttingDown.load()) {
            UINT msg = 0;
            HWND mainWnd = NULL;
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                msg = m_notifyMsg;
                mainWnd = m_hNotifyWnd;
            }
            if (hExtraNotifyWnd != mainWnd && msg) {
                PostMessageW(hExtraNotifyWnd, msg, 0, 0);
            }
        }

        // Step 2: Online GitHub check (ONLY when explicitly requested/enabled)
        if (allowOnline && !m_shuttingDown.load()) {
            FetchOnlineVersions();
            m_isChecking = false;
            NotifyUi(1, 0);
            if (hExtraNotifyWnd && IsWindow(hExtraNotifyWnd) && !m_shuttingDown.load()) {
                UINT msg = 0;
                HWND mainWnd = NULL;
                {
                    std::lock_guard<std::mutex> lock(m_mutex);
                    msg = m_notifyMsg;
                    mainWnd = m_hNotifyWnd;
                }
                if (hExtraNotifyWnd != mainWnd && msg) {
                    PostMessageW(hExtraNotifyWnd, msg, 1, 0);
                }
            }
        } else if (allowOnline) {
            m_isChecking = false;
        }
    }).detach();
}

void DepChecker::StartCheckSingleAsync(int ctlId, HWND hNotifyWnd) {
    if (m_shuttingDown.load()) return;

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
        WorkerGuard wg(this);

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

        NotifyUi(1, (LPARAM)ctlId);
        if (hNotifyWnd && IsWindow(hNotifyWnd) && !m_shuttingDown.load()) {
            UINT msg = 0;
            HWND mainWnd = NULL;
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                msg = m_notifyMsg;
                mainWnd = m_hNotifyWnd;
            }
            if (hNotifyWnd != mainWnd && msg) {
                PostMessageW(hNotifyWnd, msg, 1, (LPARAM)ctlId);
            }
        }
    }).detach();
}

void DepChecker::SetComponentUpdatingState(int ctlId, const std::wstring& phase, int progressPct, const std::wstring& logLine) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        DepItem* pItem = GetItemPtrLocked(ctlId);
        pItem->state = DepState::Updating;
        pItem->updatePhase = phase;
        pItem->updateProgress = progressPct;
        if (progressPct >= 0) {
            pItem->badgeText = pItem->name + L": " + std::to_wstring(progressPct) + L"%";
        } else if (!phase.empty()) {
            pItem->badgeText = pItem->name + L": " + phase;
        } else {
            pItem->badgeText = pItem->name + L": Updating...";
        }
        pItem->tooltipText = pItem->name + L": " + (phase.empty() ? L"Updating..." : phase) +
                             L"\n• Installing locally into AVD folder (global PATH is never modified).";
        if (!logLine.empty()) {
            pItem->AppendLog(logLine);
        }
    }
    NotifyUi(2, (LPARAM)ctlId);
}

bool DepChecker::InstallOrUpdateComponent(int ctlId, std::wstring& outMessage, bool* outRestartRequired) {
    if (outRestartRequired) *outRestartRequired = false;
    outMessage.clear();

    std::atomic<bool>* pBusyFlag = nullptr;
    if (ctlId == IDC_BTN_DEP_AVD) pBusyFlag = &m_isUpdatingAvd;
    else if (ctlId == IDC_BTN_DEP_YTDLP) pBusyFlag = &m_isUpdatingYtDlp;
    else if (ctlId == IDC_BTN_DEP_DENO) pBusyFlag = &m_isUpdatingDeno;
    else pBusyFlag = &m_isUpdatingFFmpeg;

    if (pBusyFlag->exchange(true)) {
        outMessage = GetDisplayNameForCtlId(ctlId) + L" update is already in progress.";
        return false;
    }

    struct BusyReset {
        std::atomic<bool>* flag;
        ~BusyReset() { flag->store(false); }
    } busyGuard{pBusyFlag};

    std::wstring appDirCopy;
    std::wstring cachedUrl;
    std::wstring cachedAssetName;
    std::wstring cachedLatestVer;
    unsigned long long cachedSize = 0;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        appDirCopy = m_appDir;
        DepItem* pItem = GetItemPtrLocked(ctlId);
        cachedUrl = pItem->latestAssetUrl;
        cachedAssetName = pItem->latestAssetName;
        cachedLatestVer = pItem->latestVersion;
        cachedSize = pItem->latestAssetSize;
    }

    const std::wstring compName = GetDisplayNameForCtlId(ctlId);
    const std::wstring exeName = GetExeNameForCtlId(ctlId);
    const std::wstring repo = GetRepoForCtlId(ctlId);

    auto failAndRefresh = [&](const std::wstring& errMsg) -> bool {
        outMessage = errMsg;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            DepItem* pItem = GetItemPtrLocked(ctlId);
            pItem->lastUpdateError = errMsg;
            pItem->lastOpMessage = errMsg;
            pItem->AppendLog(L"⚠ Install/Update failed: " + errMsg);
            m_lastUpdateOutput = errMsg;
        }
        pBusyFlag->store(false);
        if (ctlId == IDC_BTN_DEP_AVD) CheckLocalAvd();
        else if (ctlId == IDC_BTN_DEP_YTDLP) CheckLocalYtDlp();
        else if (ctlId == IDC_BTN_DEP_DENO) CheckLocalDeno();
        else CheckLocalFFmpeg();
        NotifyUi(2, (LPARAM)ctlId);
        return false;
    };

    SetComponentUpdatingState(ctlId, L"Fetching...", -1, L"Starting automatic install/update for " + compName + L"...");

    // 1. Always resolve latest release metadata if asset URL isn't cached yet
    if (cachedUrl.empty() || cachedAssetName.empty()) {
        std::vector<std::wstring> logs;
        auto rel = FetchGitHubLatestRelease(repo, &logs, &m_shuttingDown);
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            DepItem* pItem = GetItemPtrLocked(ctlId);
            for (const auto& l : logs) pItem->AppendLog(l);
        }
        if (!rel.success) {
            return failAndRefresh(rel.errorMessage.empty() ? L"Failed to query GitHub release metadata." : rel.errorMessage);
        }

        GitHubAsset asset;
        if (!SelectReleaseAsset(ctlId, rel, asset)) {
            return failAndRefresh(L"Could not find compatible Windows x64 release asset for " + compName +
                                  L" in release '" + Utf8ToWideDep(rel.tagName) + L"'.");
        }

        std::string cleanTag = rel.tagName;
        if (ctlId != IDC_BTN_DEP_YTDLP && !cleanTag.empty() && (cleanTag[0] == 'v' || cleanTag[0] == 'V')) {
            cleanTag = cleanTag.substr(1);
        }
        cachedLatestVer = Utf8ToWideDep(cleanTag);
        cachedAssetName = Utf8ToWideDep(asset.name);
        cachedUrl = Utf8ToWideDep(asset.downloadUrl);
        cachedSize = asset.size;

        {
            std::lock_guard<std::mutex> lock(m_mutex);
            DepItem* pItem = GetItemPtrLocked(ctlId);
            pItem->latestVersion = cachedLatestVer;
            pItem->latestAssetName = cachedAssetName;
            pItem->latestAssetUrl = cachedUrl;
            pItem->latestAssetSize = cachedSize;
        }
    }

    // 2. Determine target path (STRICTLY inside appDir; NEVER modify global PATH)
    std::wstring targetPath;
    bool shadowedPathCopy = false;
    std::wstring oldPathLocation;

    if (ctlId == IDC_BTN_DEP_AVD) {
        targetPath = Utils::GetCurrentExePath();
        if (targetPath.empty() || !Utils::IsPathInsideDirectory(targetPath, appDirCopy)) {
            targetPath = appDirCopy + L"\\AVD.exe";
        }
    } else {
        auto comp = Utils::ResolveComponent(appDirCopy, exeName);
        targetPath = ResolveLocalInstallPath(appDirCopy, comp, exeName);
        if (!comp.inProgramFolder && comp.inSystemPath) {
            shadowedPathCopy = true;
            oldPathLocation = comp.systemPath;
            std::lock_guard<std::mutex> lock(m_mutex);
            GetItemPtrLocked(ctlId)->AppendLog(
                L"Global PATH binary (" + comp.systemPath +
                L") will NOT be modified. Installing local copy next to AVD.exe at: " + targetPath);
        } else {
            std::lock_guard<std::mutex> lock(m_mutex);
            GetItemPtrLocked(ctlId)->AppendLog(L"Target local install path: " + targetPath);
        }
    }

    if (targetPath.empty() || !Utils::IsPathInsideDirectory(targetPath, appDirCopy)) {
        return failAndRefresh(L"Target install path is outside AVD's application directory.");
    }

    // 3. Download release asset into isolated staging folder inside <appDir>\temp
    std::wstring stageDir = appDirCopy + L"\\temp\\update_" + std::to_wstring(ctlId) + L"_" + std::to_wstring(GetTickCount());
    Utils::DeleteDirectoryRecursive(stageDir);
    if (!Utils::EnsureDirectoryExists(stageDir)) {
        return failAndRefresh(L"Cannot create temporary staging folder inside " + appDirCopy + L"\\temp.");
    }

    struct StageCleanup {
        std::wstring dir;
        ~StageCleanup() { Utils::DeleteDirectoryRecursive(dir); }
    } stageGuard{stageDir};

    std::wstring downloadedPath = stageDir + L"\\" + Utils::SanitizeFilename(cachedAssetName);
    SetComponentUpdatingState(ctlId, L"0%", 0, L"Downloading " + cachedAssetName + L" (" + cachedUrl + L")...");

    std::wstring dlError;
    std::vector<std::wstring> dlLogs;
    auto onProgress = [&](unsigned long long done, unsigned long long total) {
        int pct = (total > 0) ? (int)((done * 100ULL) / total) : -1;
        if (pct > 100) pct = 100;
        std::wstring phase = (pct >= 0)
            ? (L"Downloading " + std::to_wstring(pct) + L"%")
            : (L"Downloading " + Utils::FormatFileSize(done));
        SetComponentUpdatingState(ctlId, phase, pct);
    };

    if (!DownloadFileSecure(cachedUrl, downloadedPath, cachedSize, onProgress, dlError, &dlLogs)) {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            DepItem* pItem = GetItemPtrLocked(ctlId);
            for (const auto& l : dlLogs) pItem->AppendLog(l);
        }
        return failAndRefresh(dlError);
    }

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        DepItem* pItem = GetItemPtrLocked(ctlId);
        for (const auto& l : dlLogs) pItem->AppendLog(l);
    }

    // 4. Unpack ZIP archive if needed (Deno, FFmpeg) or use downloaded .exe directly (yt-dlp, AVD)
    std::wstring stagedPrimaryExe = downloadedPath;
    std::wstring stagedSecondaryExe; // ffprobe.exe for FFmpeg if present
    bool isZip = (downloadedPath.length() >= 4 &&
                  _wcsicmp(downloadedPath.c_str() + downloadedPath.length() - 4, L".zip") == 0);

    if (isZip) {
        SetComponentUpdatingState(ctlId, L"Extracting...", -1, L"Unpacking ZIP archive " + cachedAssetName + L"...");
        std::wstring extractDir = stageDir + L"\\extracted";
        std::wstring extractErr;
        std::vector<std::wstring> extractLogs;
        if (!ExtractZipArchive(downloadedPath, extractDir, extractErr, &extractLogs, &m_shuttingDown)) {
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                DepItem* pItem = GetItemPtrLocked(ctlId);
                for (const auto& l : extractLogs) pItem->AppendLog(l);
            }
            return failAndRefresh(extractErr);
        }
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            DepItem* pItem = GetItemPtrLocked(ctlId);
            for (const auto& l : extractLogs) pItem->AppendLog(l);
        }

        if (!FindFileRecursive(extractDir, exeName, stagedPrimaryExe) ||
            !Utils::IsPathInsideDirectory(stagedPrimaryExe, extractDir)) {
            return failAndRefresh(L"Archive extracted successfully, but '" + exeName + L"' was not found inside it.");
        }

        if (ctlId == IDC_BTN_DEP_FFMPEG) {
            std::wstring probePath;
            if (FindFileRecursive(extractDir, L"ffprobe.exe", probePath) &&
                Utils::IsPathInsideDirectory(probePath, extractDir)) {
                stagedSecondaryExe = probePath;
            }
        }
    }

    // 5. Verify PE binary and atomically install into AVD's local directory
    SetComponentUpdatingState(ctlId, L"Installing...", -1, L"Verifying binary and installing to " + targetPath + L"...");

    bool isSelfUpdate = (ctlId == IDC_BTN_DEP_AVD);
    std::wstring installErr;
    if (!AtomicReplaceLocalBinary(stagedPrimaryExe, targetPath, appDirCopy, isSelfUpdate, isSelfUpdate, installErr)) {
        return failAndRefresh(installErr);
    }

    if (!stagedSecondaryExe.empty()) {
        std::wstring probeTarget = Utils::GetParentDir(targetPath) + L"\\ffprobe.exe";
        std::wstring probeErr;
        if (AtomicReplaceLocalBinary(stagedSecondaryExe, probeTarget, appDirCopy, false, false, probeErr)) {
            std::lock_guard<std::mutex> lock(m_mutex);
            GetItemPtrLocked(ctlId)->AppendLog(L"Companion ffprobe.exe also installed at: " + probeTarget);
        }
    }

    // 6. Finalize state & re-verify version locally
    if (isSelfUpdate) {
        if (outRestartRequired) *outRestartRequired = true;
        outMessage = L"AVD v" + cachedLatestVer + L" downloaded and staged cleanly. Restarting AVD now...";
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_avd.lastUpdateError.clear();
            m_avd.lastOpMessage = outMessage;
            m_avd.badgeText = L"AVD: Restarting...";
            m_avd.AppendLog(L"✔ " + outMessage);
            m_lastUpdateOutput = outMessage;
        }
        NotifyUi(2, (LPARAM)ctlId);
        return true;
    }

    // Clear busy flag BEFORE CheckLocal* so CheckLocal* refreshes state/version cleanly
    pBusyFlag->store(false);

    if (ctlId == IDC_BTN_DEP_YTDLP) CheckLocalYtDlp();
    else if (ctlId == IDC_BTN_DEP_DENO) CheckLocalDeno();
    else CheckLocalFFmpeg();

    std::wstring installedVer;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        DepItem* pItem = GetItemPtrLocked(ctlId);
        installedVer = pItem->localVersion;
        pItem->lastUpdateError.clear();
        if (shadowedPathCopy) {
            outMessage = compName + L" " + installedVer + L" was installed locally next to AVD.exe:\n" + targetPath +
                         L"\n\nYour global system PATH copy (" + oldPathLocation + L") was left untouched.";
        } else {
            outMessage = compName + L" " + installedVer + L" installed successfully at:\n" + targetPath;
        }
        pItem->lastOpMessage = outMessage;
        pItem->AppendLog(L"✔ Completed: " + compName + L" " + installedVer + L" ready at " + targetPath);
        m_lastUpdateOutput = outMessage;
    }

    NotifyUi(2, (LPARAM)ctlId);
    return true;
}

void DepChecker::InstallOrUpdateComponentAsync(int ctlId, UINT doneMsg) {
    if (m_shuttingDown.load()) return;

    std::thread([this, ctlId, doneMsg]() {
        WorkerGuard wg(this);
        std::wstring msg;
        bool restartRequired = false;
        bool ok = InstallOrUpdateComponent(ctlId, msg, &restartRequired);

        HWND hWnd = NULL;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            hWnd = m_hNotifyWnd;
        }
        if (hWnd && doneMsg && !m_shuttingDown.load()) {
            LPARAM resCode = ok ? (restartRequired ? 2 : 1) : 0;
            PostMessageW(hWnd, doneMsg, (WPARAM)ctlId, resCode);
        }
    }).detach();
}

void DepChecker::AutoInstallMissingAsync(UINT doneMsg) {
    if (m_shuttingDown.load()) return;
    if (m_isAutoInstalling.exchange(true)) return;

    std::thread([this, doneMsg]() {
        WorkerGuard wg(this);

        // Perform local check first so present tools show their versions immediately before downloading missing ones
        CheckLocalAll();
        NotifyUi(0, 0);

        std::wstring appDirCopy;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            appDirCopy = m_appDir;
        }

        std::vector<int> missingIds;
        if (!Utils::ResolveComponent(appDirCopy, L"yt-dlp.exe").found) missingIds.push_back(IDC_BTN_DEP_YTDLP);
        if (!Utils::ResolveComponent(appDirCopy, L"deno.exe").found) missingIds.push_back(IDC_BTN_DEP_DENO);
        if (!Utils::ResolveComponent(appDirCopy, L"ffmpeg.exe").found) missingIds.push_back(IDC_BTN_DEP_FFMPEG);

        std::atomic<int> installedCount{0};
        std::atomic<bool> allOk{true};

        if (!missingIds.empty()) {
            std::vector<std::thread> workers;
            for (int cid : missingIds) {
                workers.emplace_back([this, cid, &installedCount, &allOk]() {
                    std::wstring msg;
                    bool ok = InstallOrUpdateComponent(cid, msg, nullptr);
                    if (ok) installedCount++;
                    else allOk = false;
                });
            }
            for (auto& t : workers) {
                if (t.joinable()) t.join();
            }
        }

        m_isAutoInstalling = false;
        NotifyUi(2, 0);

        HWND hWnd = NULL;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            hWnd = m_hNotifyWnd;
        }
        if (hWnd && doneMsg && !m_shuttingDown.load()) {
            PostMessageW(hWnd, doneMsg, (WPARAM)(allOk.load() ? 1 : 0), (LPARAM)installedCount.load());
        }
    }).detach();
}

bool DepChecker::RunYtDlpUpdate(std::wstring& outOutput) {
    return InstallOrUpdateComponent(IDC_BTN_DEP_YTDLP, outOutput, nullptr);
}

void DepChecker::RunYtDlpUpdateAsync(HWND hCallbackWnd, UINT callbackMsg) {
    if (m_shuttingDown.load()) return;
    std::thread([this, hCallbackWnd, callbackMsg]() {
        WorkerGuard wg(this);
        std::wstring outOutput;
        bool ok = RunYtDlpUpdate(outOutput);
        if (hCallbackWnd && IsWindow(hCallbackWnd) && callbackMsg && !m_shuttingDown.load()) {
            PostMessageW(hCallbackWnd, callbackMsg, ok ? 1 : 0, 0);
        }
    }).detach();
}

bool DepChecker::RunDenoUpgrade(std::wstring& outOutput) {
    return InstallOrUpdateComponent(IDC_BTN_DEP_DENO, outOutput, nullptr);
}

void DepChecker::RunDenoUpgradeAsync(HWND hCallbackWnd, UINT callbackMsg) {
    if (m_shuttingDown.load()) return;
    std::thread([this, hCallbackWnd, callbackMsg]() {
        WorkerGuard wg(this);
        std::wstring outOutput;
        bool ok = RunDenoUpgrade(outOutput);
        if (hCallbackWnd && IsWindow(hCallbackWnd) && callbackMsg && !m_shuttingDown.load()) {
            PostMessageW(hCallbackWnd, callbackMsg, ok ? 1 : 0, 0);
        }
    }).detach();
}
