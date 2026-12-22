#include "queue_manager.h"
#include "utils.h"
#include <sstream>
#include <iostream>
#include <algorithm>
#include <cwctype>
#include <map>

namespace {

bool IsAudioExtensionW(const std::wstring& extWithOrWithoutDot) {
    if (extWithOrWithoutDot.empty()) return false;
    std::wstring e = extWithOrWithoutDot;
    if (e[0] == L'.') e = e.substr(1);
    for (wchar_t& c : e) c = towlower(c);
    return (e == L"mp3" || e == L"m4a" || e == L"aac" || e == L"opus" ||
            e == L"ogg" || e == L"wav" || e == L"flac" || e == L"alac" || e == L"wma");
}

std::wstring UpperExtLabel(const std::wstring& rawExt) {
    std::wstring e = Utils::Trim(rawExt);
    if (!e.empty() && e[0] == L'.') e = e.substr(1);
    if (e.empty()) return L"";
    std::wstring low = e;
    for (wchar_t& c : low) c = towlower(c);
    if (low == L"na" || low == L"none" || low == L"unknown_video" ||
        low == L"m3u8" || low == L"mpd" || low == L"part" || low == L"ytdl") {
        return L"";
    }
    std::wstring up = e;
    for (wchar_t& c : up) c = towupper(c);
    return up;
}

bool ParsePositiveInt(const std::wstring& s, int& outVal) {
    std::wstring t = Utils::Trim(s);
    if (t.empty()) return false;
    for (wchar_t c : t) {
        if (!iswdigit(c)) return false;
    }
    try {
        long v = std::stol(t);
        if (v > 0 && v < 100000) {
            outVal = (int)v;
            return true;
        }
    } catch (...) {}
    return false;
}

bool ParsePositiveDouble(const std::wstring& s, double& outVal) {
    std::wstring t = Utils::Trim(s);
    if (t.empty()) return false;
    std::wstring low = t;
    for (wchar_t& c : low) c = towlower(c);
    if (low == L"na" || low == L"none" || low == L"n/a") return false;
    try {
        double v = std::stod(t);
        if (v > 0.0 && v < 1000000000.0) {
            outVal = v;
            return true;
        }
    } catch (...) {}
    return false;
}

std::wstring RunQuickProbeProcess(const std::wstring& exePath, const std::wstring& args, const std::wstring& workDir, DWORD timeoutMs) {
    if (exePath.empty() || !Utils::FileExists(exePath)) return L"";

    SECURITY_ATTRIBUTES sa = { sizeof(sa) };
    sa.bInheritHandle = TRUE;
    HANDLE hRead = NULL, hWrite = NULL;
    if (!CreatePipe(&hRead, &hWrite, &sa, 0)) return L"";
    SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si = { sizeof(si) };
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.hStdOutput = hWrite;
    si.hStdError = hWrite;
    si.wShowWindow = SW_HIDE;

    PROCESS_INFORMATION pi = { 0 };
    std::wstring cmd = L"\"" + exePath + L"\" " + args;
    std::vector<wchar_t> cmdBuf(cmd.begin(), cmd.end());
    cmdBuf.push_back(L'\0');

    BOOL ok = CreateProcessW(NULL, cmdBuf.data(), NULL, NULL, TRUE,
                             CREATE_NO_WINDOW, NULL,
                             workDir.empty() ? NULL : workDir.c_str(), &si, &pi);
    CloseHandle(hWrite);
    if (!ok) {
        CloseHandle(hRead);
        return L"";
    }

    std::string out;
    char buf[2048];
    DWORD startTick = GetTickCount();
    while (true) {
        DWORD avail = 0;
        if (!PeekNamedPipe(hRead, NULL, 0, NULL, &avail, NULL)) break;
        if (avail > 0) {
            DWORD rd = 0;
            DWORD toRead = (std::min)((DWORD)(sizeof(buf) - 1), avail);
            if (ReadFile(hRead, buf, toRead, &rd, NULL) && rd > 0) {
                out.append(buf, rd);
                if (out.size() > 32768) break;
            }
        } else {
            if (WaitForSingleObject(pi.hProcess, 30) == WAIT_OBJECT_0) {
                while (PeekNamedPipe(hRead, NULL, 0, NULL, &avail, NULL) && avail > 0) {
                    DWORD rd = 0;
                    DWORD toRead = (std::min)((DWORD)(sizeof(buf) - 1), avail);
                    if (ReadFile(hRead, buf, toRead, &rd, NULL) && rd > 0) out.append(buf, rd);
                    else break;
                }
                break;
            }
        }
        if (GetTickCount() - startTick > timeoutMs) {
            TerminateProcess(pi.hProcess, 1);
            break;
        }
    }

    WaitForSingleObject(pi.hProcess, 300);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    CloseHandle(hRead);

    int wlen = MultiByteToWideChar(CP_UTF8, 0, out.c_str(), (int)out.size(), NULL, 0);
    if (wlen <= 0) return L"";
    std::wstring wout(wlen, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, out.c_str(), (int)out.size(), &wout[0], wlen);
    return wout;
}

} // namespace

std::wstring QueueManager::FormatMediaInfoBadge(const std::wstring& ext, int width, int height, const std::wstring& resolutionHint, double audioBitrateKbps, bool isAudioOnly) {
    std::wstring extLabel = UpperExtLabel(ext);

    if (isAudioOnly) {
        std::wstring brLabel;
        if (audioBitrateKbps >= 8.0) {
            int kbps = (int)(audioBitrateKbps + 0.5);
            brLabel = std::to_wstring(kbps) + L" kbps";
        }
        if (!extLabel.empty() && !brLabel.empty()) return extLabel + L" \x2022 " + brLabel;
        return !extLabel.empty() ? extLabel : brLabel;
    }

    int w = width;
    int h = height;
    if ((w <= 0 || h <= 0) && !resolutionHint.empty()) {
        std::wstring hintLow = resolutionHint;
        for (wchar_t& c : hintLow) c = towlower(c);
        size_t xPos = hintLow.find(L'x');
        if (xPos != std::wstring::npos) {
            int pw = 0, ph = 0;
            if (ParsePositiveInt(hintLow.substr(0, xPos), pw) &&
                ParsePositiveInt(hintLow.substr(xPos + 1), ph)) {
                w = pw;
                h = ph;
            }
        }
    }

    std::wstring resLabel;
    if (w > 0 && h > 0) {
        bool isStandardLandscape = (w >= h) &&
            (h == 2160 || h == 1440 || h == 1080 || h == 720 || h == 540 || h == 480 || h == 360 || h == 240 || h == 144);
        if (isStandardLandscape) {
            resLabel = std::to_wstring(h) + L"p";
        } else {
            resLabel = std::to_wstring(w) + L"x" + std::to_wstring(h);
        }
    } else if (h > 0) {
        resLabel = std::to_wstring(h) + L"p";
    }

    if (!extLabel.empty() && !resLabel.empty()) return extLabel + L" \x2022 " + resLabel;
    return !extLabel.empty() ? extLabel : resLabel;
}

bool QueueManager::ParseYtDlpMetaLine(const std::wstring& payload, int formatCode, std::wstring& outMediaInfo, bool& outIsAudioOnly) {
    // Format: ext|width|height|resolution|abr|tbr|vcodec|acodec
    std::vector<std::wstring> parts;
    size_t start = 0;
    while (start <= payload.size()) {
        size_t bar = payload.find(L'|', start);
        if (bar == std::wstring::npos) {
            parts.push_back(Utils::Trim(payload.substr(start)));
            break;
        }
        parts.push_back(Utils::Trim(payload.substr(start, bar - start)));
        start = bar + 1;
    }
    if (parts.size() < 6) return false;

    std::wstring ext = parts[0];
    int width = 0, height = 0;
    ParsePositiveInt(parts[1], width);
    ParsePositiveInt(parts[2], height);
    std::wstring resHint = parts[3];
    double abr = 0.0, tbr = 0.0;
    ParsePositiveDouble(parts[4], abr);
    ParsePositiveDouble(parts[5], tbr);
    std::wstring vcodec = (parts.size() > 6) ? parts[6] : L"";
    for (wchar_t& c : vcodec) c = towlower(c);
    std::wstring resHintLow = resHint;
    for (wchar_t& c : resHintLow) c = towlower(c);

    bool audioOnly = (formatCode == 2 || formatCode == 3) ||
                     (vcodec == L"none") ||
                     (resHintLow == L"audio only") ||
                     IsAudioExtensionW(ext);

    if (formatCode == 2) {
        ext = L"mp3";
    }

    double bitrateKbps = (abr > 0.0) ? abr : tbr;
    std::wstring badge = FormatMediaInfoBadge(ext, width, height, resHint, bitrateKbps, audioOnly);
    if (badge.empty()) return false;

    outMediaInfo = badge;
    outIsAudioOnly = audioOnly;
    return true;
}

bool QueueManager::ProbeFileMediaInfo(const std::wstring& filePath, int formatCode, const std::wstring& appDir, std::wstring& outMediaInfo, bool& outIsAudioOnly) {
    if (filePath.empty() || !Utils::FileExists(filePath)) return false;

    std::wstring ext = Utils::GetFileExtension(filePath);
    bool audioOnly = (formatCode == 2 || formatCode == 3) || IsAudioExtensionW(ext);
    int width = 0, height = 0;
    double audioKbps = 0.0;
    double formatKbps = 0.0;
    bool hasVideoStream = false;

    auto ffprobeComp = Utils::ResolveComponent(appDir, L"ffprobe.exe");
    if (ffprobeComp.found) {
        std::wstring args = L"-v error -show_entries stream=codec_type,width,height,bit_rate:format=bit_rate -of default=noprint_wrappers=1 \"" + filePath + L"\"";
        std::wstring out = RunQuickProbeProcess(ffprobeComp.path, args, appDir, 2000);
        std::wstringstream ss(out);
        std::wstring line;
        std::wstring curType;
        while (std::getline(ss, line)) {
            line = Utils::Trim(line);
            if (line.rfind(L"codec_type=", 0) == 0) {
                curType = line.substr(11);
                if (curType == L"video") hasVideoStream = true;
            } else if (line.rfind(L"width=", 0) == 0 && curType == L"video") {
                int v = 0;
                if (ParsePositiveInt(line.substr(6), v) && width == 0) width = v;
            } else if (line.rfind(L"height=", 0) == 0 && curType == L"video") {
                int v = 0;
                if (ParsePositiveInt(line.substr(7), v) && height == 0) height = v;
            } else if (line.rfind(L"bit_rate=", 0) == 0) {
                double bps = 0.0;
                if (ParsePositiveDouble(line.substr(9), bps)) {
                    double kbps = bps / 1000.0;
                    if (curType == L"audio" && audioKbps <= 0.0) {
                        audioKbps = kbps;
                    } else if (formatKbps <= 0.0) {
                        formatKbps = kbps;
                    }
                }
            }
        }
        if (hasVideoStream && !IsAudioExtensionW(ext)) {
            audioOnly = false;
        } else if (!hasVideoStream && (audioKbps > 0.0 || formatKbps > 0.0)) {
            audioOnly = true;
        }
    } else {
        // Fallback: fast ffmpeg -i header probe
        auto ffmpegComp = Utils::ResolveComponent(appDir, L"ffmpeg.exe");
        if (ffmpegComp.found) {
            std::wstring out = RunQuickProbeProcess(ffmpegComp.path, L"-hide_banner -i \"" + filePath + L"\"", appDir, 2000);
            std::wstringstream ss(out);
            std::wstring line;
            while (std::getline(ss, line)) {
                if (line.find(L"Video:") != std::wstring::npos) {
                    hasVideoStream = true;
                    // Look for ", WxH" pattern
                    for (size_t i = 0; i < line.size(); ++i) {
                        if (line[i] == L'x' && i > 1 && i + 1 < line.size() && iswdigit(line[i - 1]) && iswdigit(line[i + 1])) {
                            size_t l = i - 1;
                            while (l > 0 && iswdigit(line[l - 1])) l--;
                            size_t r = i + 1;
                            while (r < line.size() && iswdigit(line[r])) r++;
                            int pw = 0, ph = 0;
                            if (ParsePositiveInt(line.substr(l, i - l), pw) &&
                                ParsePositiveInt(line.substr(i + 1, r - (i + 1)), ph) &&
                                pw >= 64 && ph >= 64) {
                                width = pw;
                                height = ph;
                                break;
                            }
                        }
                    }
                } else if (line.find(L"Audio:") != std::wstring::npos || line.find(L"bitrate:") != std::wstring::npos) {
                    size_t kbPos = line.find(L" kb/s");
                    if (kbPos != std::wstring::npos && kbPos > 0) {
                        size_t l = kbPos;
                        while (l > 0 && (iswdigit(line[l - 1]) || line[l - 1] == L'.')) l--;
                        double kbps = 0.0;
                        if (ParsePositiveDouble(line.substr(l, kbPos - l), kbps)) {
                            if (line.find(L"Audio:") != std::wstring::npos && audioKbps <= 0.0) audioKbps = kbps;
                            else if (formatKbps <= 0.0) formatKbps = kbps;
                        }
                    }
                }
            }
            if (hasVideoStream && !IsAudioExtensionW(ext)) audioOnly = false;
        }
    }

    double finalBr = (audioKbps > 0.0) ? audioKbps : formatKbps;
    std::wstring badge = FormatMediaInfoBadge(ext, width, height, L"", finalBr, audioOnly);
    if (badge.empty()) return false;

    outMediaInfo = badge;
    outIsAudioOnly = audioOnly;
    return true;
}

std::wstring QueueManager::StripStagingAutonumberPrefix(const std::wstring& filename) {
    // Matches staging prefix "avd00001_" (9 chars: "avd" + 5 digits + "_")
    if (filename.size() > 9 &&
        filename[0] == L'a' && filename[1] == L'v' && filename[2] == L'd' &&
        iswdigit(filename[3]) && iswdigit(filename[4]) && iswdigit(filename[5]) &&
        iswdigit(filename[6]) && iswdigit(filename[7]) && filename[8] == L'_') {
        return filename.substr(9);
    }
    return filename;
}

std::vector<std::wstring> QueueManager::BuildMultiFilePreferredNames(const std::vector<std::wstring>& stagedFilenames, const std::wstring& safeCustomBase, int formatCode) {
    std::vector<std::wstring> result;
    if (stagedFilenames.empty()) return result;

    struct NameParts {
        std::wstring stem;
        std::wstring stemLower;
        std::wstring ext;
    };

    std::vector<NameParts> parts;
    parts.reserve(stagedFilenames.size());
    std::map<std::wstring, int> stemCounts;

    for (const auto& staged : stagedFilenames) {
        std::wstring fname = Utils::GetFilenameFromPath(staged);
        std::wstring ext = Utils::GetFileExtension(fname);
        if (ext.empty()) {
            ext = (formatCode == 2) ? L".mp3" : L".mp4";
        }

        std::wstring stem;
        if (!safeCustomBase.empty()) {
            stem = Utils::StripFileExtension(safeCustomBase, ext);
        } else {
            std::wstring cleanName = StripStagingAutonumberPrefix(fname);
            stem = Utils::StripFileExtension(cleanName, ext);
        }
        stem = Utils::Trim(stem);
        while (!stem.empty() && (stem.back() == L'.' || stem.back() == L' ')) {
            stem.pop_back();
        }
        if (stem.empty()) {
            stem = L"video";
        }

        std::wstring stemLower = stem;
        for (wchar_t& c : stemLower) c = towlower(c);

        stemCounts[stemLower]++;
        parts.push_back({ stem, stemLower, ext });
    }

    // If yt-dlp synthesized identical-base " #1", " #2", ... suffixes (common on multi-video X/Twitter posts),
    // normalize them to uniform " (1)", " (2)" numbering so filenames stay consistent across all sites
    if (parts.size() >= 2 && safeCustomBase.empty()) {
        std::vector<std::wstring> strippedBases;
        strippedBases.reserve(parts.size());
        bool allHadHashIndex = true;
        for (const auto& p : parts) {
            size_t hashPos = p.stem.rfind(L" #");
            if (hashPos == std::wstring::npos || hashPos == 0) {
                allHadHashIndex = false;
                break;
            }
            int idxVal = 0;
            if (!ParsePositiveInt(p.stem.substr(hashPos + 2), idxVal)) {
                allHadHashIndex = false;
                break;
            }
            std::wstring base = Utils::Trim(p.stem.substr(0, hashPos));
            while (!base.empty() && (base.back() == L'.' || base.back() == L' ')) {
                base.pop_back();
            }
            if (base.empty()) {
                allHadHashIndex = false;
                break;
            }
            strippedBases.push_back(base);
        }

        if (allHadHashIndex && strippedBases.size() == parts.size()) {
            std::wstring firstBaseLower = strippedBases[0];
            for (wchar_t& c : firstBaseLower) c = towlower(c);
            bool allSameBase = true;
            for (size_t i = 1; i < strippedBases.size(); ++i) {
                std::wstring bLow = strippedBases[i];
                for (wchar_t& c : bLow) c = towlower(c);
                if (bLow != firstBaseLower) {
                    allSameBase = false;
                    break;
                }
            }
            if (allSameBase) {
                stemCounts.clear();
                for (size_t i = 0; i < parts.size(); ++i) {
                    parts[i].stem = strippedBases[i];
                    parts[i].stemLower = firstBaseLower;
                    stemCounts[firstBaseLower]++;
                }
            }
        }
    }

    result.reserve(parts.size());
    if (parts.size() == 1) {
        result.push_back(parts[0].stem + parts[0].ext);
        return result;
    }

    std::map<std::wstring, int> groupNextIndex;
    for (const auto& p : parts) {
        if (stemCounts[p.stemLower] >= 2) {
            int idx = ++groupNextIndex[p.stemLower];
            result.push_back(p.stem + L" (" + std::to_wstring(idx) + L")" + p.ext);
        } else {
            result.push_back(p.stem + p.ext);
        }
    }
    return result;
}

std::wstring QueueManager::FormatYtDlpErrorReason(const std::wstring& line) {
    if (line.find(L"Unsupported URL") != std::wstring::npos || line.find(L"is not a valid URL") != std::wstring::npos) {
        return L"Unsupported site/link";
    }
    if (line.find(L"429") != std::wstring::npos || line.find(L"Too Many Requests") != std::wstring::npos) {
        return L"Blocked (HTTP 429: Rate limited)";
    }
    if (line.find(L"403") != std::wstring::npos || line.find(L"Forbidden") != std::wstring::npos) {
        return L"Blocked (HTTP 403: Forbidden)";
    }
    if (line.find(L"404") != std::wstring::npos || line.find(L"Not Found") != std::wstring::npos) {
        return L"Video Not Found (404)";
    }
    if (line.find(L"503") != std::wstring::npos || line.find(L"500") != std::wstring::npos) {
        return L"Server Down / Unavailable";
    }
    if (line.find(L"getaddrinfo failed") != std::wstring::npos ||
        line.find(L"Connection reset") != std::wstring::npos ||
        line.find(L"timed out") != std::wstring::npos ||
        line.find(L"Network is unreachable") != std::wstring::npos) {
        return L"Connection lost / Network error";
    }
    if (line.find(L"No video could be found") != std::wstring::npos) {
        return L"No video found (post may be NSFW/age-restricted or require login)";
    }
    if (line.find(L"NSFW") != std::wstring::npos ||
        line.find(L"age-restricted") != std::wstring::npos ||
        line.find(L"confirm your age") != std::wstring::npos ||
        line.find(L"login required") != std::wstring::npos ||
        line.find(L"Private video") != std::wstring::npos ||
        line.find(L"Sign in") != std::wstring::npos) {
        return L"Private / Age-restricted media (login required)";
    }
    if (line.find(L"No video formats") != std::wstring::npos) {
        return L"No video formats found";
    }

    size_t errPos = line.find(L"ERROR:");
    std::wstring msg = (errPos != std::wstring::npos) ? Utils::Trim(line.substr(errPos + 6)) : Utils::Trim(line);

    // Strip noisy "[extractor] <video_id>: " prefix so the actual error text is readable
    if (!msg.empty() && msg[0] == L'[') {
        size_t closeBracket = msg.find(L']');
        if (closeBracket != std::wstring::npos && closeBracket + 1 < msg.size()) {
            std::wstring rest = Utils::Trim(msg.substr(closeBracket + 1));
            size_t colonSpace = rest.find(L": ");
            if (colonSpace != std::wstring::npos && colonSpace > 0 && colonSpace < 48) {
                std::wstring maybeId = rest.substr(0, colonSpace);
                if (maybeId.find(L' ') == std::wstring::npos) {
                    rest = Utils::Trim(rest.substr(colonSpace + 2));
                }
            }
            if (!rest.empty()) msg = rest;
        }
    }

    if (msg.length() > 160) {
        msg = msg.substr(0, 157) + L"...";
    }
    return msg;
}

bool QueueManager::IsAuthOrRestrictionFailure(const std::wstring& logOutput, const std::wstring& errorReason) {
    std::wstring combined = logOutput + L"\n" + errorReason;
    std::wstring low = combined;
    for (wchar_t& c : low) c = towlower(c);

    // HARD EXCLUSIONS: Never retry with cookies on rate limits, unsupported URLs, or network/server outages
    // (retrying with cookies on 429/rate-limit risks flagging the user's account as a bot)
    const wchar_t* exclusions[] = {
        L"http error 429",
        L"too many requests",
        L"rate limit",
        L"rate-limit",
        L"unsupported url",
        L"is not a valid url",
        L"getaddrinfo failed",
        L"connection reset",
        L"timed out",
        L"network is unreachable",
        L"http error 500",
        L"http error 502",
        L"http error 503",
        L"http error 504"
    };
    for (const wchar_t* ex : exclusions) {
        if (low.find(ex) != std::wstring::npos) {
            return false;
        }
    }

    // AUTH / RESTRICTION INDICATORS (X/Twitter NSFW & protected tweets, Bluesky, YouTube age/members, Patreon, etc.)
    const wchar_t* indicators[] = {
        L"no video could be found in this tweet",
        L"nsfw",
        L"age-restricted",
        L"age restricted",
        L"confirm your age",
        L"sign in to confirm",
        L"sign in",
        L"login required",
        L"must be logged in",
        L"log in to view",
        L"requires authentication",
        L"authentication required",
        L"use --cookies",
        L"cookies are needed",
        L"private video",
        L"members-only",
        L"members only",
        L"subscribers-only",
        L"protected tweets",
        L"tweets are protected",
        L"only available for registered users",
        L"inappropriate for some users",
        L"sensitive content",
        L"http error 401",
        L"unauthorized",
        L"http error 403",
        L"403: forbidden"
    };
    for (const wchar_t* ind : indicators) {
        if (low.find(ind) != std::wstring::npos) {
            return true;
        }
    }
    return false;
}

QueueManager::QueueManager() {
}

QueueManager::~QueueManager() {
    Shutdown();
}

void QueueManager::TerminateProcessTreeExternal(DWORD pid, HANDLE hDupProcess, HANDLE hDupJob) {
    // 1. Kernel-level Windows Job Object termination: instant (<1ms) kill of entire process tree
    //    (including PyInstaller bootloader children, deno.exe, and ffmpeg.exe even if parent PID exited)
    bool killedByJob = false;
    if (hDupJob != NULL) {
        if (TerminateJobObject(hDupJob, 1)) {
            killedByJob = true;
        }
        CloseHandle(hDupJob);
    }

    // 2. Fallback / reinforcement via explicit System32 taskkill.exe if Job Object was unavailable
    if (!killedByJob && pid != 0) {
        wchar_t sysDir[MAX_PATH] = { 0 };
        UINT sysLen = GetSystemDirectoryW(sysDir, MAX_PATH);
        std::wstring taskkillExe = (sysLen > 0 && sysLen < MAX_PATH)
                                   ? (std::wstring(sysDir) + L"\\taskkill.exe")
                                   : L"taskkill.exe";
        std::wstring killCmd = L"\"" + taskkillExe + L"\" /F /T /PID " + std::to_wstring(pid);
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

    if (hDupProcess != NULL) {
        if (!killedByJob) {
            TerminateProcess(hDupProcess, 1);
        }
        CloseHandle(hDupProcess);
    }
}

void QueueManager::Shutdown() {
    m_shuttingDown = true;

    struct KillTarget {
        DWORD pid = 0;
        HANDLE hProc = NULL;
        HANDLE hJob = NULL;
    };
    std::vector<KillTarget> toKill;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_notifyHwnd = NULL;
        for (auto& item : m_items) {
            if (item->status == ItemStatus::Downloading) {
                item->isCancelled = true;
                KillTarget kt;
                kt.pid = item->processId;
                if (item->hProcess != NULL) {
                    DuplicateHandle(GetCurrentProcess(), item->hProcess, GetCurrentProcess(), &kt.hProc, PROCESS_TERMINATE, FALSE, 0);
                }
                if (item->hJob != NULL) {
                    DuplicateHandle(GetCurrentProcess(), item->hJob, GetCurrentProcess(), &kt.hJob, JOB_OBJECT_TERMINATE, FALSE, 0);
                }
                if (kt.pid != 0 || kt.hProc != NULL || kt.hJob != NULL) {
                    toKill.push_back(kt);
                }
            }
        }
    }

    // Always terminate child process trees OUTSIDE m_mutex to prevent deadlocks
    m_cookieCv.notify_all();
    for (auto& entry : toKill) {
        TerminateProcessTreeExternal(entry.pid, entry.hProc, entry.hJob);
    }

    // Wait cleanly for detached workers to exit before destroying QueueManager members
    std::unique_lock<std::mutex> lock(m_mutex);
    m_workerCv.wait_for(lock, std::chrono::milliseconds(5000), [this]() { return m_activeWorkers == 0; });
}

void QueueManager::Init(HWND notifyHwnd, const std::wstring& appDir) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_notifyHwnd = notifyHwnd;
        m_appDir = appDir;
        m_shuttingDown = false;
    }

    // Ensure temp folders exist inside application folder
    std::wstring tempDir = appDir + L"\\temp";
    Utils::EnsureDirectoryExists(tempDir);
    Utils::EnsureDirectoryExists(tempDir + L"\\deno");

    CleanOrphanedTempFiles();
}

void QueueManager::CleanJobTempDir(const std::wstring& jobDir) {
    if (jobDir.empty() || !Utils::DirectoryExists(jobDir)) return;

    std::wstring searchPattern = jobDir + L"\\*";
    WIN32_FIND_DATAW fd;
    HANDLE hFind = FindFirstFileW(searchPattern.c_str(), &fd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) {
                continue;
            }
            std::wstring entryPath = jobDir + L"\\" + fd.cFileName;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                CleanJobTempDir(entryPath);
            } else {
                SetFileAttributesW(entryPath.c_str(), FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(entryPath.c_str());
            }
        } while (FindNextFileW(hFind, &fd));
        FindClose(hFind);
    }
    RemoveDirectoryW(jobDir.c_str());
}

void QueueManager::CleanOrphanedTempFiles() {
    // Clean up partial downloads or leftover job folders in app temp folder (preserve temp\deno cache)
    std::wstring tempDir = m_appDir + L"\\temp";
    std::wstring searchPattern = tempDir + L"\\*";
    WIN32_FIND_DATAW fd;
    HANDLE hFind = FindFirstFileW(searchPattern.c_str(), &fd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) {
                continue;
            }
            std::wstring entryPath = tempDir + L"\\" + fd.cFileName;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (_wcsnicmp(fd.cFileName, L"job_", 4) == 0 ||
                    _wcsnicmp(fd.cFileName, L"update_", 7) == 0) {
                    CleanJobTempDir(entryPath);
                }
            } else {
                DeleteFileW(entryPath.c_str());
            }
        } while (FindNextFileW(hFind, &fd));
        FindClose(hFind);
    }
}

bool QueueManager::IsPathOwnedOrReservedLocked(const std::wstring& candidatePath, int excludeItemId) const {
    for (const auto& r : m_reservedDestPaths) {
        if (_wcsicmp(r.c_str(), candidatePath.c_str()) == 0) {
            return true;
        }
    }
    for (const auto& item : m_items) {
        if (item->id != excludeItemId && !item->fullPath.empty()) {
            if (_wcsicmp(item->fullPath.c_str(), candidatePath.c_str()) == 0) {
                return true;
            }
        }
    }
    return false;
}

bool QueueManager::MoveFileWithoutOverwrite(const std::wstring& sourcePath, const std::wstring& saveDir, const std::wstring& preferredFilename, int itemId, std::wstring& outFinalPath, std::wstring& outFinalName, DWORD* outSysError) {
    outFinalPath.clear();
    outFinalName.clear();
    if (outSysError) *outSysError = 0;

    if (sourcePath.empty() || !Utils::FileExists(sourcePath)) {
        if (outSysError) *outSysError = ERROR_FILE_NOT_FOUND;
        return false;
    }

    std::wstring cleanSaveDir = saveDir;
    while (!cleanSaveDir.empty() && (cleanSaveDir.back() == L'\\' || cleanSaveDir.back() == L'/')) {
        cleanSaveDir.pop_back();
    }
    if (cleanSaveDir.empty()) {
        cleanSaveDir = Utils::GetParentDir(sourcePath);
    }
    Utils::EnsureDirectoryExists(cleanSaveDir);

    std::wstring cleanName = Utils::GetFilenameFromPath(preferredFilename);
    // Strip temporary .part/.ytdl extensions if somehow present
    if (cleanName.length() > 5 &&
        (_wcsicmp(cleanName.substr(cleanName.length() - 5).c_str(), L".part") == 0 ||
         _wcsicmp(cleanName.substr(cleanName.length() - 5).c_str(), L".ytdl") == 0)) {
        cleanName = cleanName.substr(0, cleanName.length() - 5);
    }

    // Normalize any OS-illegal filename characters while keeping common symbols intact
    for (wchar_t& ch : cleanName) {
        if (ch == L'\"') {
            ch = L'\'';
        } else if (ch < 32 || ch == L'<' || ch == L'>' || ch == L':' ||
                   ch == L'/' || ch == L'\\' || ch == L'|' || ch == L'?' || ch == L'*') {
            ch = L'_';
        }
    }

    // Preserve source container extension so dotted titles never lose their format extension
    std::wstring srcExt = Utils::GetFileExtension(Utils::GetFilenameFromPath(sourcePath));
    if (!srcExt.empty() &&
        (_wcsicmp(srcExt.c_str(), L".part") == 0 ||
         _wcsicmp(srcExt.c_str(), L".ytdl") == 0 ||
         _wcsicmp(srcExt.c_str(), L".tmp") == 0)) {
        srcExt.clear();
    }

    std::wstring ext;
    std::wstring stem;
    if (!srcExt.empty()) {
        cleanName = Utils::EnsureFileExtension(cleanName, srcExt);
        ext = srcExt;
        stem = Utils::StripFileExtension(cleanName, ext);
    } else {
        ext = Utils::GetFileExtension(cleanName);
        stem = (!ext.empty() && cleanName.length() > ext.length())
               ? cleanName.substr(0, cleanName.length() - ext.length())
               : cleanName;
    }
    stem = Utils::Trim(stem);
    while (!stem.empty() && (stem.back() == L'.' || stem.back() == L' ')) {
        stem.pop_back();
    }
    if (stem.empty()) {
        stem = L"video";
    }

    // Prefix reserved Windows DOS device names
    std::wstring upperStem = stem;
    for (auto& c : upperStem) c = towupper(c);
    const wchar_t* reserved[] = {
        L"CON", L"PRN", L"AUX", L"NUL",
        L"COM1", L"COM2", L"COM3", L"COM4", L"COM5", L"COM6", L"COM7", L"COM8", L"COM9",
        L"LPT1", L"LPT2", L"LPT3", L"LPT4", L"LPT5", L"LPT6", L"LPT7", L"LPT8", L"LPT9"
    };
    for (const wchar_t* res : reserved) {
        if (upperStem == res) {
            stem = L"_" + stem;
            break;
        }
    }

    // Detect optional trailing sequence suffix " (N)" (1..999) so multi-video names like
    // "Title (1).mp4" preserve their index under MAX_PATH clamping and increment cleanly on collision
    std::wstring baseStem = stem;
    int explicitNum = 0;
    if (stem.size() >= 4 && stem.back() == L')') {
        size_t openPos = stem.rfind(L" (");
        if (openPos != std::wstring::npos && openPos > 0) {
            std::wstring numPart = stem.substr(openPos + 2, stem.size() - openPos - 3);
            int parsed = 0;
            if (ParsePositiveInt(numPart, parsed) && parsed >= 1 && parsed <= 999) {
                baseStem = stem.substr(0, openPos);
                while (!baseStem.empty() && (baseStem.back() == L'.' || baseStem.back() == L' ')) {
                    baseStem.pop_back();
                }
                if (!baseStem.empty()) {
                    explicitNum = parsed;
                } else {
                    baseStem = stem;
                }
            }
        }
    }

    // Enforce MAX_PATH headroom so suffix " (999)" + ext always fits safely without truncating "(1)"
    size_t overhead = cleanSaveDir.length() + 1 + ext.length() + 10;
    size_t maxStemLen = (overhead < 248) ? (248 - overhead) : 16;
    if (baseStem.length() > maxStemLen) {
        baseStem = baseStem.substr(0, maxStemLen);
        while (!baseStem.empty() && (baseStem.back() == L'.' || baseStem.back() == L' ')) {
            baseStem.pop_back();
        }
        if (baseStem.empty()) baseStem = L"video";
    }

    for (int suffix = 0; suffix <= 10000; ++suffix) {
        std::wstring candidateName;
        if (explicitNum > 0) {
            candidateName = baseStem + L" (" + std::to_wstring(explicitNum + suffix) + L")" + ext;
        } else {
            candidateName = (suffix == 0)
                            ? (baseStem + ext)
                            : (baseStem + L" (" + std::to_wstring(suffix) + L")" + ext);
        }
        std::wstring candidatePath = cleanSaveDir + L"\\" + candidateName;

        if (GetFileAttributesW(candidatePath.c_str()) != INVALID_FILE_ATTRIBUTES) {
            continue;
        }

        bool reservedOk = false;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (GetFileAttributesW(candidatePath.c_str()) == INVALID_FILE_ATTRIBUTES &&
                !IsPathOwnedOrReservedLocked(candidatePath, itemId)) {
                m_reservedDestPaths.push_back(candidatePath);
                reservedOk = true;
            }
        }
        if (!reservedOk) {
            continue;
        }

        // Atomic move without MOVEFILE_REPLACE_EXISTING: Windows kernel guarantees zero overwrites
        BOOL moved = MoveFileExW(sourcePath.c_str(), candidatePath.c_str(), MOVEFILE_COPY_ALLOWED);
        DWORD err = moved ? 0 : GetLastError();

        {
            std::lock_guard<std::mutex> lock(m_mutex);
            for (auto it = m_reservedDestPaths.begin(); it != m_reservedDestPaths.end(); ++it) {
                if (_wcsicmp(it->c_str(), candidatePath.c_str()) == 0) {
                    m_reservedDestPaths.erase(it);
                    break;
                }
            }
        }

        if (moved) {
            outFinalPath = candidatePath;
            outFinalName = candidateName;
            return true;
        }

        if (err == ERROR_FILE_EXISTS || err == ERROR_ALREADY_EXISTS ||
            GetFileAttributesW(candidatePath.c_str()) != INVALID_FILE_ATTRIBUTES) {
            continue;
        }

        if (outSysError) *outSysError = err;
        return false;
    }

    if (outSysError) *outSysError = ERROR_ALREADY_EXISTS;
    return false;
}

void QueueManager::SetMaxConcurrent(int maxConcurrent) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_maxConcurrent = (maxConcurrent < 1) ? 1 : (maxConcurrent > 8 ? 8 : maxConcurrent);
    }
    ProcessQueue();
}

int QueueManager::GetMaxConcurrent() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_maxConcurrent;
}

int QueueManager::AddItem(const std::wstring& url, const std::wstring& customFilename, int formatCode, const std::wstring& saveDir, const std::wstring& referer, const std::string& sessionCookiesNetscape, bool hadInvalidOrExpiredCookies) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_nextId++;

    auto item = std::make_shared<QueueItem>();
    item->id = m_nextId;
    item->url = url;
    item->customFilename = customFilename;
    item->formatCode = formatCode;
    item->isAudioOnly = (formatCode == 2 || formatCode == 3);
    item->saveDirectory = saveDir;
    item->referer = referer;
    item->sessionCookiesNetscape = sessionCookiesNetscape;
    item->hadInvalidOrExpiredCookies = hadInvalidOrExpiredCookies;
    item->cookieRetryAttempted = false;
    item->dateAdded = Utils::GetCurrentDateTimeString();
    item->status = ItemStatus::Queued;
    item->statusText = L"Queued";
    item->progress = 0.0f;

    switch (formatCode) {
        case 0: item->formatStr = L"Auto"; break;
        case 1: item->formatStr = L"MP4"; break;
        case 2: item->formatStr = L"MP3"; break;
        case 3: item->formatStr = L"Audio"; break;
        default: item->formatStr = L"Auto"; break;
    }

    if (!customFilename.empty()) {
        std::wstring safeName = Utils::SanitizeFilename(customFilename);
        item->customFilename = safeName;
        item->displayTitle = safeName;
        item->finalFilename = safeName;
    } else {
        item->customFilename.clear();
        item->displayTitle = url;
    }

    m_items.push_back(item);

    int active = 0, queued = 0;
    for (const auto& it : m_items) {
        if (it->status == ItemStatus::Downloading) active++;
        else if (it->status == ItemStatus::Queued) queued++;
    }
    if (m_notifyHwnd) {
        PostMessageW(m_notifyHwnd, WM_AVD_QUEUE_STATE, (WPARAM)active, (LPARAM)queued);
    }

    return item->id;
}

void QueueManager::CancelItem(int itemId) {
    HANDLE hProcToKill = NULL;
    HANDLE hJobToKill = NULL;
    DWORD pidToKill = 0;

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (auto& item : m_items) {
            if (item->id == itemId) {
                if (item->status == ItemStatus::Downloading) {
                    item->isCancelled = true;
                    item->statusText = L"Canceling...";
                    if (item->hProcess != NULL) {
                        DuplicateHandle(GetCurrentProcess(), item->hProcess, GetCurrentProcess(), &hProcToKill, PROCESS_TERMINATE, FALSE, 0);
                    }
                    if (item->hJob != NULL) {
                        DuplicateHandle(GetCurrentProcess(), item->hJob, GetCurrentProcess(), &hJobToKill, JOB_OBJECT_TERMINATE, FALSE, 0);
                    }
                    pidToKill = item->processId;
                    if (m_notifyHwnd) {
                        PostMessageW(m_notifyHwnd, WM_AVD_ITEM_UPDATE, (WPARAM)item->id, 0);
                    }
                } else if (item->status == ItemStatus::Queued) {
                    item->status = ItemStatus::Cancelled;
                    item->statusText = L"Canceled";
                    item->isCancelled = true;
                    std::fill(item->sessionCookiesNetscape.begin(), item->sessionCookiesNetscape.end(), '\0');
                    item->sessionCookiesNetscape.clear();
                    item->sessionCookiesNetscape.shrink_to_fit();
                    if (m_notifyHwnd) {
                        PostMessageW(m_notifyHwnd, WM_AVD_ITEM_UPDATE, (WPARAM)item->id, 0);
                    }
                }
                break;
            }
        }
    }

    // Kill process tree OUTSIDE the lock to prevent deadlock with UI thread or WorkerThread
    m_cookieCv.notify_all();
    TerminateProcessTreeExternal(pidToKill, hProcToKill, hJobToKill);

    ProcessQueue();
}

bool QueueManager::RetryItem(int itemId) {
    bool found = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (auto& item : m_items) {
            if (item->id == itemId) {
                if (item->status == ItemStatus::Downloading) {
                    return false;
                }
                item->status = ItemStatus::Queued;
                item->statusText = L"Queued";
                item->errorReason.clear();
                item->mediaInfo.clear();
                item->partLabel.clear();
                item->playlistIndex = 0;
                item->playlistCount = 0;
                item->stagedFiles.clear();
                // Safety: manual Retry NEVER reuses previously supplied session cookies
                std::fill(item->sessionCookiesNetscape.begin(), item->sessionCookiesNetscape.end(), '\0');
                item->sessionCookiesNetscape.clear();
                item->sessionCookiesNetscape.shrink_to_fit();
                item->isAudioOnly = (item->formatCode == 2 || item->formatCode == 3);
                item->progress = 0.0f;
                item->sizeStr = L"-";
                item->speedEtaStr = L"-";
                item->fullPath.clear();
                item->stagedPath.clear();
                item->finalFilename = item->customFilename;
                item->isCancelled = false;
                item->logOutput.clear();

                if (m_notifyHwnd) {
                    PostMessageW(m_notifyHwnd, WM_AVD_ITEM_UPDATE, (WPARAM)item->id, 0);
                }
                found = true;
                break;
            }
        }
    }
    if (!found) return false;

    ProcessQueue();
    return true;
}

bool QueueManager::DeleteItem(int itemId, bool deleteFileFromDisk) {
    std::shared_ptr<QueueItem> target;
    HANDLE hProcToKill = NULL;
    HANDLE hJobToKill = NULL;
    DWORD pidToKill = 0;
    std::wstring fullPathToDelete;
    std::wstring jobDirToClean;

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (auto it = m_items.begin(); it != m_items.end(); ++it) {
            if ((*it)->id == itemId) {
                target = *it;
                if (target->status == ItemStatus::Downloading) {
                    target->isCancelled = true;
                    if (target->hProcess != NULL) {
                        DuplicateHandle(GetCurrentProcess(), target->hProcess, GetCurrentProcess(), &hProcToKill, PROCESS_TERMINATE, FALSE, 0);
                    }
                    if (target->hJob != NULL) {
                        DuplicateHandle(GetCurrentProcess(), target->hJob, GetCurrentProcess(), &hJobToKill, JOB_OBJECT_TERMINATE, FALSE, 0);
                    }
                    pidToKill = target->processId;
                }
                fullPathToDelete = target->fullPath;
                jobDirToClean = m_appDir + L"\\temp\\job_" + std::to_wstring(target->id);
                m_items.erase(it);
                m_items.shrink_to_fit();
                break;
            }
        }
    }

    // Terminate process tree OUTSIDE the lock
    m_cookieCv.notify_all();
    TerminateProcessTreeExternal(pidToKill, hProcToKill, hJobToKill);

    if (target && deleteFileFromDisk) {
        if (!fullPathToDelete.empty() && Utils::FileExists(fullPathToDelete)) {
            DeleteFileW(fullPathToDelete.c_str());
        }
    }

    if (target) {
        CleanJobTempDir(jobDirToClean);
        std::lock_guard<std::mutex> lock(m_mutex);
        target->logOutput.clear();
        target->logOutput.shrink_to_fit();
        std::fill(target->sessionCookiesNetscape.begin(), target->sessionCookiesNetscape.end(), '\0');
        target->sessionCookiesNetscape.clear();
        target->sessionCookiesNetscape.shrink_to_fit();
    }

    ProcessQueue();
    return (target != nullptr);
}

bool QueueManager::RenameItem(int itemId, const std::wstring& newName, std::wstring* outErrorReason) {
    std::lock_guard<std::mutex> lock(m_mutex);
    for (auto& item : m_items) {
        if (item->id == itemId) {
            if (item->status == ItemStatus::Downloading) {
                if (outErrorReason) *outErrorReason = L"Cannot rename a file while it is currently downloading.";
                return false;
            }

            std::wstring safeName = Utils::SanitizeFilename(newName);
            std::wstring trimmedInput = Utils::Trim(newName);
            if (safeName.empty() || trimmedInput.empty() ||
                trimmedInput.find_first_not_of(L"._ <>:\"/\\|?*\t\r\n") == std::wstring::npos) {
                if (outErrorReason) *outErrorReason = L"The filename contains no valid Windows characters.";
                return false;
            }

            if (item->status == ItemStatus::Completed) {
                if (item->fullPath.empty() || !Utils::FileExists(item->fullPath)) {
                    item->status = ItemStatus::Failed;
                    item->statusText = L"Missing";
                    item->speedEtaStr = L"File Missing";
                    item->progress = 0.0f;
                    item->errorReason = L"File not found on disk";
                    if (m_notifyHwnd) {
                        PostMessageW(m_notifyHwnd, WM_AVD_ITEM_UPDATE, (WPARAM)item->id, 0);
                    }
                    if (outErrorReason) *outErrorReason = L"Original file was deleted or moved outside AVD.\nItem status has been set to Missing.";
                    return false;
                }

                std::wstring ext = Utils::GetFileExtension(item->fullPath);
                std::wstring finalName = Utils::EnsureFileExtension(safeName, ext);

                std::wstring cleanDir = item->saveDirectory;
                while (cleanDir.length() > 3 && (cleanDir.back() == L'\\' || cleanDir.back() == L'/')) {
                    cleanDir.pop_back();
                }
                std::wstring newFullPath = cleanDir + L"\\" + finalName;
                if (_wcsicmp(item->fullPath.c_str(), newFullPath.c_str()) == 0) {
                    item->finalFilename = finalName;
                    item->displayTitle = finalName;
                    return true;
                }

                if (Utils::FileExists(newFullPath)) {
                    if (outErrorReason) *outErrorReason = L"A file named \"" + finalName + L"\" already exists in the save folder.\nPlease choose a different filename.";
                    return false;
                }

                if (MoveFileW(item->fullPath.c_str(), newFullPath.c_str())) {
                    item->fullPath = newFullPath;
                    item->finalFilename = finalName;
                    item->displayTitle = finalName;
                    item->partLabel.clear();
                    return true;
                } else {
                    DWORD err = GetLastError();
                    if (err == ERROR_SHARING_VIOLATION || err == ERROR_LOCK_VIOLATION || err == ERROR_ACCESS_DENIED) {
                        if (outErrorReason) *outErrorReason = L"The file is in use by another program (such as VLC or Windows Media Player).\nPlease close other programs using the file and try again.";
                    } else if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) {
                        item->status = ItemStatus::Failed;
                        item->statusText = L"Missing";
                        item->speedEtaStr = L"File Missing";
                        item->progress = 0.0f;
                        item->errorReason = L"File not found on disk";
                        if (m_notifyHwnd) {
                            PostMessageW(m_notifyHwnd, WM_AVD_ITEM_UPDATE, (WPARAM)item->id, 0);
                        }
                        if (outErrorReason) *outErrorReason = L"Original file was deleted or moved outside AVD.\nItem status has been set to Missing.";
                    } else {
                        if (outErrorReason) *outErrorReason = L"Failed to rename file (System error code " + std::to_wstring(err) + L").";
                    }
                    return false;
                }
            } else {
                item->customFilename = safeName;
                item->displayTitle = safeName;
                item->finalFilename = safeName;
                return true;
            }
        }
    }
    if (outErrorReason) *outErrorReason = L"Item was not found in the queue.";
    return false;
}

bool QueueManager::MarkItemMissing(int itemId) {
    std::lock_guard<std::mutex> lock(m_mutex);
    for (auto& item : m_items) {
        if (item->id == itemId) {
            item->status = ItemStatus::Failed;
            item->statusText = L"Missing";
            item->speedEtaStr = L"File Missing";
            item->progress = 0.0f;
            item->errorReason = L"File not found on disk";
            if (m_notifyHwnd) {
                PostMessageW(m_notifyHwnd, WM_AVD_ITEM_UPDATE, (WPARAM)item->id, 0);
            }
            return true;
        }
    }
    return false;
}

bool QueueManager::UpdateCompletedItemAfterRename(int itemId, const std::wstring& newFullPath, const std::wstring& newFinalName, const std::wstring& newDisplayTitle, const std::wstring& newDateAdded) {
    std::lock_guard<std::mutex> lock(m_mutex);
    for (auto& item : m_items) {
        if (item->id == itemId) {
            if (!newFullPath.empty()) item->fullPath = newFullPath;
            if (!newFinalName.empty()) item->finalFilename = newFinalName;
            if (!newDisplayTitle.empty()) item->displayTitle = newDisplayTitle;
            item->status = ItemStatus::Completed;
            item->statusText = L"Completed";
            item->speedEtaStr = L"Done";
            item->progress = 100.0f;
            if (!newDateAdded.empty()) item->dateAdded = newDateAdded;
            return true;
        }
    }
    return false;
}

void QueueManager::ClearCompleted() {
    std::lock_guard<std::mutex> lock(m_mutex);
    for (auto it = m_items.begin(); it != m_items.end(); ) {
        if ((*it)->status == ItemStatus::Completed ||
            (*it)->status == ItemStatus::Cancelled ||
            (*it)->status == ItemStatus::Failed) {
            (*it)->logOutput.clear();
            (*it)->logOutput.shrink_to_fit();
            it = m_items.erase(it);
        } else {
            ++it;
        }
    }
    m_items.shrink_to_fit();
}

QueueItemSnapshot QueueManager::MakeSnapshotLocked(const QueueItem& item) {
    QueueItemSnapshot s;
    s.id = item.id;
    s.url = item.url;
    s.customFilename = item.customFilename;
    s.displayTitle = item.displayTitle;
    s.finalFilename = item.finalFilename;
    s.fullPath = item.fullPath;
    s.referer = item.referer;
    s.formatStr = item.formatStr;
    s.formatCode = item.formatCode;
    s.mediaInfo = item.mediaInfo;
    s.partLabel = item.partLabel;
    s.isAudioOnly = item.isAudioOnly;
    s.saveDirectory = item.saveDirectory;
    s.sizeStr = item.sizeStr;
    s.speedEtaStr = item.speedEtaStr;
    s.progress = item.progress;
    s.status = item.status;
    s.statusText = item.statusText;
    s.errorReason = item.errorReason;
    s.dateAdded = item.dateAdded;
    s.logOutput = item.logOutput;
    return s;
}

bool QueueManager::GetItemSnapshot(int itemId, QueueItemSnapshot& outSnap) {
    std::lock_guard<std::mutex> lock(m_mutex);
    for (const auto& item : m_items) {
        if (item->id == itemId) {
            outSnap = MakeSnapshotLocked(*item);
            return true;
        }
    }
    return false;
}

std::vector<QueueItemSnapshot> QueueManager::GetAllItemSnapshots() {
    std::lock_guard<std::mutex> lock(m_mutex);
    std::vector<QueueItemSnapshot> snaps;
    snaps.reserve(m_items.size());
    for (const auto& item : m_items) {
        snaps.push_back(MakeSnapshotLocked(*item));
    }
    return snaps;
}

std::shared_ptr<QueueItem> QueueManager::GetItemById(int itemId) {
    std::lock_guard<std::mutex> lock(m_mutex);
    for (const auto& item : m_items) {
        if (item->id == itemId) {
            return item;
        }
    }
    return nullptr;
}

std::vector<std::shared_ptr<QueueItem>> QueueManager::GetAllItems() {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_items;
}

void QueueManager::GetCounts(int& outActive, int& outQueued, int& outCompleted) {
    std::lock_guard<std::mutex> lock(m_mutex);
    outActive = 0;
    outQueued = 0;
    outCompleted = 0;
    for (const auto& item : m_items) {
        if (item->status == ItemStatus::Downloading) outActive++;
        else if (item->status == ItemStatus::Queued) outQueued++;
        else if (item->status == ItemStatus::Completed) outCompleted++;
    }
}

std::shared_ptr<QueueItem> QueueManager::FindExistingItemByUrl(const std::wstring& url) {
    std::lock_guard<std::mutex> lock(m_mutex);
    for (const auto& item : m_items) {
        if (item->status != ItemStatus::Downloading && item->status != ItemStatus::Queued) {
            if (Utils::IsSameUrl(item->url, url)) {
                return item;
            }
        }
    }
    return nullptr;
}

std::shared_ptr<QueueItem> QueueManager::FindCompletedItemByUrl(const std::wstring& url) {
    std::lock_guard<std::mutex> lock(m_mutex);
    for (const auto& item : m_items) {
        if (item->status == ItemStatus::Completed && Utils::IsSameUrl(item->url, url)) {
            return item;
        }
    }
    return nullptr;
}

bool QueueManager::IsUrlActiveOrQueued(const std::wstring& url) {
    std::lock_guard<std::mutex> lock(m_mutex);
    for (const auto& item : m_items) {
        if ((item->status == ItemStatus::Downloading || item->status == ItemStatus::Queued) &&
            Utils::IsSameUrl(item->url, url)) {
            return true;
        }
    }
    return false;
}

void QueueManager::ValidateExistingFiles() {
    std::lock_guard<std::mutex> lock(m_mutex);
    for (auto& item : m_items) {
        if (item->status == ItemStatus::Completed) {
            if (item->fullPath.empty() || !Utils::FileExists(item->fullPath)) {
                item->status = ItemStatus::Failed;
                item->statusText = L"Missing";
                item->speedEtaStr = L"File Missing";
                item->progress = 0.0f;
                item->errorReason = L"File not found on disk";
                if (m_notifyHwnd) {
                    PostMessageW(m_notifyHwnd, WM_AVD_ITEM_UPDATE, (WPARAM)item->id, 0);
                }
            }
        }
    }
}

void QueueManager::LoadInitialHistory(const std::vector<HistoryItem>& histList) {
    std::lock_guard<std::mutex> lock(m_mutex);
    for (const auto& h : histList) {
        m_nextId++;
        auto item = std::make_shared<QueueItem>();
        item->id = m_nextId;
        item->url = h.url;
        item->finalFilename = h.filename;
        item->displayTitle = h.filename.empty() ? h.url : h.filename;
        item->formatStr = h.format.empty() ? L"Auto" : h.format;
        if (_wcsicmp(item->formatStr.c_str(), L"MP4") == 0) {
            item->formatCode = 1;
        } else if (_wcsicmp(item->formatStr.c_str(), L"MP3") == 0) {
            item->formatCode = 2;
        } else if (_wcsicmp(item->formatStr.c_str(), L"Audio") == 0) {
            item->formatCode = 3;
        } else {
            item->formatCode = 0;
        }
        item->fullPath = h.fullPath;
        item->isAudioOnly = (item->formatCode == 2 || item->formatCode == 3) || IsAudioExtensionW(Utils::GetFileExtension(h.fullPath));
        if (!h.mediaInfo.empty()) {
            item->mediaInfo = h.mediaInfo;
        } else if (!h.fullPath.empty()) {
            item->mediaInfo = UpperExtLabel(Utils::GetFileExtension(h.fullPath));
        }
        item->sizeStr = h.sizeStr.empty() ? L"-" : h.sizeStr;
        item->dateAdded = h.date;

        if (!h.fullPath.empty()) {
            size_t slash = h.fullPath.find_last_of(L"\\/");
            if (slash != std::wstring::npos) {
                item->saveDirectory = h.fullPath.substr(0, slash);
            }
        }
        if (item->saveDirectory.empty()) {
            item->saveDirectory = m_appDir + L"\\downloads";
        }

        if (!h.fullPath.empty() && Utils::FileExists(h.fullPath)) {
            item->speedEtaStr = L"Done";
            item->progress = 100.0f;
            item->status = ItemStatus::Completed;
            item->statusText = L"Completed";
        } else {
            item->speedEtaStr = L"File Missing";
            item->progress = 0.0f;
            item->status = ItemStatus::Failed;
            item->statusText = L"Missing";
            item->errorReason = L"File not found on disk";
        }

        m_items.push_back(item);
    }
}

void QueueManager::ProcessQueue() {
    if (m_shuttingDown.load()) return;

    std::lock_guard<std::mutex> lock(m_mutex);
    int activeCount = 0;
    int queuedCount = 0;
    for (const auto& item : m_items) {
        if (item->status == ItemStatus::Downloading) {
            activeCount++;
        } else if (item->status == ItemStatus::Queued) {
            queuedCount++;
        }
    }

    if (m_isPaused || !m_componentsReady || m_shuttingDown.load() || m_cookieDownloadActive) {
        if (m_notifyHwnd) {
            PostMessageW(m_notifyHwnd, WM_AVD_QUEUE_STATE, (WPARAM)activeCount, (LPARAM)queuedCount);
        }
        return; // Hold dispatch while paused, shutting down, installing components, or running an active cookie download
    }

    while (activeCount < m_maxConcurrent) {
        std::shared_ptr<QueueItem> nextItem = nullptr;
        for (auto& item : m_items) {
            if (item->status == ItemStatus::Queued) {
                nextItem = item;
                break;
            }
        }

        if (!nextItem) break;

        nextItem->status = ItemStatus::Downloading;
        nextItem->statusText = L"Connecting...";
        nextItem->isCancelled = false;
        activeCount++;
        if (queuedCount > 0) queuedCount--;
        m_activeWorkers++;

        if (m_notifyHwnd) {
            PostMessageW(m_notifyHwnd, WM_AVD_ITEM_UPDATE, (WPARAM)nextItem->id, 0);
        }

        std::thread([this, nextItem]() {
            WorkerThread(nextItem);
        }).detach();
    }

    if (m_notifyHwnd) {
        PostMessageW(m_notifyHwnd, WM_AVD_QUEUE_STATE, (WPARAM)activeCount, (LPARAM)queuedCount);
    }
}

void QueueManager::SetPaused(bool paused) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_isPaused = paused;
    }
    if (!paused) {
        ProcessQueue();
    }
}

bool QueueManager::IsPaused() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_isPaused;
}

void QueueManager::SetComponentsReady(bool ready) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_componentsReady = ready;
    }
    if (ready) {
        ProcessQueue();
    }
}

bool QueueManager::AreComponentsReady() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_componentsReady;
}

int QueueManager::GetActiveCount() {
    std::lock_guard<std::mutex> lock(m_mutex);
    int active = 0;
    for (const auto& item : m_items) {
        if (item->status == ItemStatus::Downloading) {
            active++;
        }
    }
    return active;
}

void QueueManager::SetCookieCooldownMs(int cooldownMs) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_cookieCooldownMs = (cooldownMs < 0) ? 0 : (cooldownMs > 60000 ? 60000 : cooldownMs);
}

int QueueManager::GetCookieCooldownMs() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_cookieCooldownMs;
}

bool QueueManager::IsCookieDownloadActive() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_cookieDownloadActive;
}

bool QueueManager::AcquireCookieSessionSlot(const std::shared_ptr<QueueItem>& item) {
    std::unique_lock<std::mutex> lock(m_mutex);
    while (true) {
        if (m_shuttingDown.load() || (item && item->isCancelled.load())) {
            return false;
        }

        // 1. Strictly serialize cookie-authenticated downloads (max 1 at a time regardless of Parallel setting)
        if (m_cookieDownloadActive) {
            if (item) {
                item->statusText = L"Cooldown";
                item->speedEtaStr = L"Waiting for active session download to finish...";
                if (m_notifyHwnd) {
                    PostMessageW(m_notifyHwnd, WM_AVD_ITEM_UPDATE, (WPARAM)item->id, 0);
                }
            }
            m_cookieCv.wait_for(lock, std::chrono::milliseconds(500), [this, &item]() {
                return m_shuttingDown.load() || (item && item->isCancelled.load()) || !m_cookieDownloadActive;
            });
            continue;
        }

        // 2. Enforce anti-bot cooldown delay (default 5 seconds) after the previous cookie download finished
        auto now = std::chrono::steady_clock::now();
        if (m_cookieCooldownMs > 0 && now < m_nextCookieAllowedTime) {
            auto remMs = std::chrono::duration_cast<std::chrono::milliseconds>(m_nextCookieAllowedTime - now).count();
            int remSec = (int)((remMs + 999) / 1000);
            if (remSec < 1) remSec = 1;
            if (item) {
                item->statusText = L"Cooldown";
                item->speedEtaStr = L"Session cooldown: " + std::to_wstring(remSec) + L"s (anti-bot safety)";
                if (m_notifyHwnd) {
                    PostMessageW(m_notifyHwnd, WM_AVD_ITEM_UPDATE, (WPARAM)item->id, 0);
                }
            }
            auto waitStep = (remMs < 500) ? std::chrono::milliseconds(remMs) : std::chrono::milliseconds(500);
            m_cookieCv.wait_for(lock, waitStep, [this, &item]() {
                return m_shuttingDown.load() || (item && item->isCancelled.load());
            });
            continue;
        }

        // 3. Slot free & cooldown elapsed: claim exclusive cookie download slot
        m_cookieDownloadActive = true;
        return true;
    }
}

void QueueManager::ReleaseCookieSessionSlot() {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_cookieDownloadActive = false;
        m_nextCookieAllowedTime = std::chrono::steady_clock::now() + std::chrono::milliseconds(m_cookieCooldownMs);
    }
    m_cookieCv.notify_all();
}

void QueueManager::ParseWorkerLine(const std::wstring& line, std::shared_ptr<QueueItem> item) {
    std::lock_guard<std::mutex> lock(m_mutex);

    // Only log non-progress, non-internal-meta lines to keep log clean and bounded
    // Memory protection: Cap in-memory log to 16KB with sliding window trimming
    bool isProgressLine = (line.find(L"[download]") != std::wstring::npos && line.find(L"%") != std::wstring::npos && line.find(L"100%") == std::wstring::npos);
    bool isInternalMeta = (line.find(L"[AVD_META] ") != std::wstring::npos || line.find(L"[AVD_PL] ") != std::wstring::npos);
    if (!isProgressLine && !isInternalMeta) {
        if (item->logOutput.size() > 16384) {
            std::wstring header = item->logOutput.substr(0, 2048);
            std::wstring tail = item->logOutput.substr(item->logOutput.size() - 8192);
            item->logOutput = header + L"\r\n[... log trimmed to prevent memory overload ...]\r\n" + tail + line + L"\r\n";
        } else {
            item->logOutput += line + L"\r\n";
        }
    }

    // Check title:
    if (line.rfind(L"title:", 0) == 0) {
        std::wstring parsedTitle = Utils::Trim(line.substr(6));
        if (!parsedTitle.empty()) {
            item->displayTitle = parsedTitle;
        }
    }

    // Check error lines:
    // e.g. ERROR: Unsupported URL: https://...
    // e.g. ERROR: [twitter] 2135023421238939786: No video could be found in this tweet
    if (line.find(L"ERROR:") != std::wstring::npos) {
        item->errorReason = FormatYtDlpErrorReason(line);
    }

    // Check multi-video playlist progress: "[AVD_PL] 1/2" or "[download] Downloading item 1 of 2"
    // Shown via partLabel ONLY while downloading; cleared automatically upon completion
    size_t plPos = line.find(L"[AVD_PL] ");
    if (plPos != std::wstring::npos) {
        std::wstring plSpec = Utils::Trim(line.substr(plPos + 9));
        size_t slashPos = plSpec.find(L'/');
        if (slashPos != std::wstring::npos) {
            int pIdx = 0, pTotal = 0;
            if (ParsePositiveInt(plSpec.substr(0, slashPos), pIdx) &&
                ParsePositiveInt(plSpec.substr(slashPos + 1), pTotal) && pTotal > 1) {
                item->playlistIndex = pIdx;
                item->playlistCount = pTotal;
                item->partLabel = std::to_wstring(pIdx) + L"/" + std::to_wstring(pTotal);
            }
        }
    } else {
        size_t dlItemPos = line.find(L"Downloading item ");
        if (dlItemPos != std::wstring::npos) {
            std::wstring after = Utils::Trim(line.substr(dlItemPos + 17));
            size_t ofWord = after.find(L" of ");
            if (ofWord != std::wstring::npos) {
                int pIdx = 0, pTotal = 0;
                if (ParsePositiveInt(after.substr(0, ofWord), pIdx) &&
                    ParsePositiveInt(after.substr(ofWord + 4), pTotal) && pTotal > 1) {
                    item->playlistIndex = pIdx;
                    item->playlistCount = pTotal;
                    item->partLabel = std::to_wstring(pIdx) + L"/" + std::to_wstring(pTotal);
                }
            }
        }
    }

    // Check progress
    size_t dlPos = line.find(L"[download]");
    size_t pctPos = line.find(L'%');
    if (dlPos != std::wstring::npos && pctPos != std::wstring::npos && pctPos > dlPos) {
        size_t start = pctPos - 1;
        while (start > dlPos + 10 && (iswdigit(line[start]) || line[start] == L'.' || line[start] == L' ')) {
            start--;
        }
        std::wstring pctStr = Utils::Trim(line.substr(start + 1, pctPos - start - 1));
        try {
            float pct = std::stof(pctStr);
            item->progress = pct;
            item->statusText = L"Downloading";

            std::wstring rest = Utils::Trim(line.substr(pctPos + 1));
            size_t ofPos = rest.find(L"of");
            size_t atPos = rest.find(L"at");
            size_t etaPos = rest.find(L"ETA");

            if (ofPos != std::wstring::npos && atPos != std::wstring::npos && atPos > ofPos) {
                std::wstring s = Utils::Trim(rest.substr(ofPos + 2, atPos - (ofPos + 2)));
                if (s.rfind(L"~", 0) == 0) s = Utils::Trim(s.substr(1));
                item->sizeStr = s;
            }

            if (atPos != std::wstring::npos) {
                if (etaPos != std::wstring::npos) {
                    std::wstring speed = Utils::Trim(rest.substr(atPos + 2, etaPos - (atPos + 2)));
                    std::wstring etaPart = Utils::Trim(rest.substr(etaPos + 3));
                    // Cleanly split optional trailing "(frag X/Y)" to avoid nested parentheses
                    size_t fragOpen = etaPart.find(L"(frag ");
                    if (fragOpen != std::wstring::npos) {
                        std::wstring etaOnly = Utils::Trim(etaPart.substr(0, fragOpen));
                        std::wstring fragText = Utils::Trim(etaPart.substr(fragOpen + 1));
                        if (!fragText.empty() && fragText.back() == L')') fragText.pop_back();
                        item->speedEtaStr = speed + L"  \x2022  ETA " + etaOnly + L"  \x2022  " + fragText;
                    } else {
                        item->speedEtaStr = speed + L"  \x2022  ETA " + etaPart;
                    }
                } else {
                    item->speedEtaStr = Utils::Trim(rest.substr(atPos + 2));
                }
            }
        } catch (...) {
        }
    }

    // Check [AVD_META] ext|width|height|resolution|abr|tbr|vcodec|acodec
    size_t metaPos = line.find(L"[AVD_META] ");
    if (metaPos != std::wstring::npos) {
        std::wstring parsedMeta;
        bool parsedAudio = false;
        if (ParseYtDlpMetaLine(line.substr(metaPos + 11), item->formatCode, parsedMeta, parsedAudio)) {
            item->mediaInfo = parsedMeta;
            item->isAudioOnly = parsedAudio;
        }
    }

    // Helper to strip temporary part extensions
    auto StripPartExtension = [](std::wstring str) {
        if (str.length() > 5 && _wcsicmp(str.substr(str.length() - 5).c_str(), L".part") == 0) {
            str = str.substr(0, str.length() - 5);
        } else if (str.length() > 5 && _wcsicmp(str.substr(str.length() - 5).c_str(), L".ytdl") == 0) {
            str = str.substr(0, str.length() - 5);
        }
        return str;
    };

    // Check Destination:
    size_t destPos = line.find(L"Destination: ");
    if (destPos != std::wstring::npos) {
        std::wstring dest = Utils::Trim(line.substr(destPos + 13));
        if (!dest.empty()) {
            std::wstring strippedDest = StripPartExtension(dest);
            item->stagedPath = strippedDest;
            std::wstring fname = StripStagingAutonumberPrefix(Utils::GetFilenameFromPath(strippedDest));
            item->finalFilename = fname;
            if (item->displayTitle == item->url || item->displayTitle.empty()) {
                item->displayTitle = fname;
            }
        }
    }

    // Check [MoveFiles] Moving file "..." to "..."
    size_t movePos = line.find(L"[MoveFiles] Moving file");
    if (movePos != std::wstring::npos) {
        size_t toPos = line.find(L" to \"", movePos);
        if (toPos != std::wstring::npos) {
            size_t pathStart = toPos + 5;
            size_t pathEnd = line.find(L"\"", pathStart);
            if (pathEnd != std::wstring::npos) {
                std::wstring movedDest = StripPartExtension(line.substr(pathStart, pathEnd - pathStart));
                item->stagedPath = movedDest;
                std::wstring fname = StripStagingAutonumberPrefix(Utils::GetFilenameFromPath(movedDest));
                item->finalFilename = fname;
                if (item->displayTitle == item->url || item->displayTitle.empty()) {
                    item->displayTitle = fname;
                }
            }
        }
    }

    // Check [AVD_FILE] <filepath>
    size_t avdPos = line.find(L"[AVD_FILE] ");
    if (avdPos != std::wstring::npos) {
        std::wstring stagedFile = Utils::Trim(line.substr(avdPos + 11));
        if (!stagedFile.empty()) {
            std::wstring strippedStaged = StripPartExtension(stagedFile);
            item->stagedPath = strippedStaged;
            bool alreadyTracked = false;
            for (const auto& existingPath : item->stagedFiles) {
                if (_wcsicmp(existingPath.c_str(), strippedStaged.c_str()) == 0) {
                    alreadyTracked = true;
                    break;
                }
            }
            if (!alreadyTracked) {
                item->stagedFiles.push_back(strippedStaged);
            }
            std::wstring fname = StripStagingAutonumberPrefix(Utils::GetFilenameFromPath(strippedStaged));
            item->finalFilename = fname;
            if (item->displayTitle == item->url || item->displayTitle.empty()) {
                item->displayTitle = item->finalFilename;
            }
        }
    }

    if (m_notifyHwnd) {
        PostMessageW(m_notifyHwnd, WM_AVD_ITEM_UPDATE, (WPARAM)item->id, 0);
    }
}

void QueueManager::WorkerThread(std::shared_ptr<QueueItem> item) {
    struct WorkerExitGuard {
        QueueManager* self;
        ~WorkerExitGuard() {
            {
                std::lock_guard<std::mutex> lock(self->m_mutex);
                if (self->m_activeWorkers > 0) self->m_activeWorkers--;
            }
            self->m_workerCv.notify_all();
        }
    } exitGuard{this};

    std::wstring appDirCopy;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        appDirCopy = m_appDir;
    }

    // 1. Safety check: Verify yt-dlp.exe, deno.exe, and ffmpeg.exe exist before doing anything
    std::wstring missing;
    if (!Utils::CheckPrerequisites(appDirCopy, missing)) {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            item->status = ItemStatus::Failed;
            item->statusText = L"Error: Missing prerequisites";
            item->errorReason = L"Missing components (yt-dlp/deno/ffmpeg)";
            item->logOutput = L"AVD Prerequisite Error:\r\n"
                              L"Required component(s) are missing from both the program folder and system PATH:\r\n"
                              + missing +
                              L"\r\nClick any red component badge at the bottom to install automatically.\r\n";
            if (m_notifyHwnd) {
                PostMessageW(m_notifyHwnd, WM_AVD_ITEM_FINISHED, (WPARAM)item->id, 0);
            }
        }
        ProcessQueue();
        return;
    }

    auto ytdlpComp = Utils::ResolveComponent(appDirCopy, L"yt-dlp.exe");
    auto denoComp = Utils::ResolveComponent(appDirCopy, L"deno.exe");
    auto ffmpegComp = Utils::ResolveComponent(appDirCopy, L"ffmpeg.exe");

    std::wstring ytdlpExe = ytdlpComp.path;
    std::wstring denoArg = denoComp.found ? (L"--js-runtimes \"deno:" + denoComp.path + L"\" ") : L"";
    std::wstring ffmpegDir = ffmpegComp.parentDir.empty() ? ffmpegComp.path : ffmpegComp.parentDir;
    std::wstring ffmpegArg = ffmpegComp.found ? (L"--ffmpeg-location \"" + ffmpegDir + L"\" ") : L"";

    // Format argument
    std::wstring formatArgs;
    switch (item->formatCode) {
        case 0:
            formatArgs = L"";
            break;
        case 1:
            formatArgs = L"-S \"res,ext:mp4:m4a\" ";
            break;
        case 2:
            formatArgs = L"-x --audio-format mp3 ";
            break;
        case 3:
            formatArgs = L"-x ";
            break;
    }

    std::wstring saveDir;
    std::wstring customNameCopy;
    std::wstring refererCopy;
    std::string sessionCookiesCopy;
    bool hadInvalidOrExpiredCookies = false;
    bool cookieRetryAlreadyDone = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        saveDir = item->saveDirectory;
        customNameCopy = item->customFilename;
        refererCopy = item->referer;
        sessionCookiesCopy = item->sessionCookiesNetscape;
        hadInvalidOrExpiredCookies = item->hadInvalidOrExpiredCookies;
        cookieRetryAlreadyDone = item->cookieRetryAttempted;
        item->stagedPath.clear();
        item->stagedFiles.clear();
        item->fullPath.clear();
        item->partLabel.clear();
        item->playlistIndex = 0;
        item->playlistCount = 0;
    }

    auto wipeCookies = [&]() {
        if (!sessionCookiesCopy.empty()) {
            std::fill(sessionCookiesCopy.begin(), sessionCookiesCopy.end(), '\0');
            sessionCookiesCopy.clear();
            sessionCookiesCopy.shrink_to_fit();
        }
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!item->sessionCookiesNetscape.empty()) {
            std::fill(item->sessionCookiesNetscape.begin(), item->sessionCookiesNetscape.end(), '\0');
            item->sessionCookiesNetscape.clear();
            item->sessionCookiesNetscape.shrink_to_fit();
        }
    };

    // Clean save directory path (no trailing slashes)
    while (!saveDir.empty() && (saveDir.back() == L'\\' || saveDir.back() == L'/')) {
        saveDir.pop_back();
    }
    Utils::EnsureDirectoryExists(saveDir);

    // App internal temp directory and strictly isolated per-job staging directory
    // Keeping staging isolated prevents yt-dlp --no-overwrites from falsely skipping different URLs
    // or overwriting existing files in saveDir before collision-free naming runs.
    std::wstring tempDir = m_appDir + L"\\temp";
    Utils::EnsureDirectoryExists(tempDir);
    std::wstring denoCacheDir = tempDir + L"\\deno";
    Utils::EnsureDirectoryExists(denoCacheDir);
    std::wstring jobDir = tempDir + L"\\job_" + std::to_wstring(item->id);
    CleanJobTempDir(jobDir);
    Utils::EnsureDirectoryExists(jobDir);

    std::wstring outputFilenameTemplate;
    std::wstring safeCustomBase;
    if (!customNameCopy.empty()) {
        safeCustomBase = Utils::SanitizeFilename(customNameCopy);
        // Download using an ASCII-safe staging template inside isolated jobDir;
        // MoveFileWithoutOverwrite applies safeCustomBase + real container extension afterwards,
        // preventing yt-dlp template parsing errors on '%' or special characters in titles.
        outputFilenameTemplate = L"\"media_%(autonumber)05d.%(ext)s\"";
        std::lock_guard<std::mutex> lock(m_mutex);
        item->finalFilename = safeCustomBase;
    } else {
        // Unique autonumber prefix prevents yt-dlp --no-overwrites from skipping extra videos
        // inside a multi-video post that share the same title; stripped on finalization.
        outputFilenameTemplate = L"\"avd%(autonumber)05d_%(title).160B.%(ext)s\"";
    }

    // URL sanitization (strip quotes, newlines)
    std::wstring safeUrl = item->url;
    safeUrl.erase(std::remove(safeUrl.begin(), safeUrl.end(), L'\"'), safeUrl.end());
    safeUrl.erase(std::remove(safeUrl.begin(), safeUrl.end(), L'\r'), safeUrl.end());
    safeUrl.erase(std::remove(safeUrl.begin(), safeUrl.end(), L'\n'), safeUrl.end());

    // Optional validated referer argument
    std::wstring refererArg;
    if (!refererCopy.empty()) {
        std::wstring cleanRef = Utils::ValidateAndSanitizeUrl(refererCopy);
        cleanRef.erase(std::remove(cleanRef.begin(), cleanRef.end(), L'\"'), cleanRef.end());
        cleanRef.erase(std::remove(cleanRef.begin(), cleanRef.end(), L'\r'), cleanRef.end());
        cleanRef.erase(std::remove(cleanRef.begin(), cleanRef.end(), L'\n'), cleanRef.end());
        if (!cleanRef.empty()) {
            refererArg = L"--referer \"" + cleanRef + L"\" ";
        }
    }

    // Safe stream options compatible across all sites and yt-dlp versions
    // --windows-filenames preserves spaces, hyphens, quotes, dots, parentheses, and Unicode while keeping Win32 safety
    std::wstring streamOptions = L"--retries 10 --fragment-retries 10 --windows-filenames ";

    // Stage output and temp fragments inside isolated jobDir; finalized atomically into saveDir on completion
    std::wstring pathArgs = L"-P \"home:" + jobDir + L"\" -P \"temp:" + jobDir + L"\" ";

    auto buildCmdLine = [&](const std::wstring& cookieFilePath) -> std::wstring {
        std::wstring cookieArg = cookieFilePath.empty() ? L"" : (L"--cookies \"" + cookieFilePath + L"\" ");
        return L"\"" + ytdlpExe + L"\" --no-simulate --no-overwrites --progress --newline --no-mtime "
             + streamOptions
             + L"--print \"before_dl:[AVD_PL] %(playlist_index)s/%(playlist_count)s\" "
             + L"--print \"before_dl:[AVD_META] %(ext)s|%(width)s|%(height)s|%(resolution)s|%(abr)s|%(tbr)s|%(vcodec)s|%(acodec)s\" "
             + L"--print \"after_move:[AVD_META] %(ext)s|%(width)s|%(height)s|%(resolution)s|%(abr)s|%(tbr)s|%(vcodec)s|%(acodec)s\" "
             + L"--print \"after_move:[AVD_FILE] %(filepath)s\" "
             + cookieArg + denoArg + ffmpegArg + refererArg + formatArgs + pathArgs + L"-o " + outputFilenameTemplate + L" \"" + safeUrl + L"\"";
    };

    // Build isolated environment block containing component paths and DENO_DIR
    // Strictly read-only: never modifies the host process PATH or system environment
    std::wstring prependPath = L"";
    if (ffmpegComp.found && !ffmpegComp.parentDir.empty()) {
        prependPath += ffmpegComp.parentDir + L";";
    }
    if (denoComp.found && !denoComp.parentDir.empty()) {
        prependPath += denoComp.parentDir + L";";
    }
    if (ytdlpComp.found && !ytdlpComp.parentDir.empty()) {
        prependPath += ytdlpComp.parentDir + L";";
    }
    prependPath += m_appDir;

    std::vector<wchar_t> envBlock = Utils::BuildChildEnvironmentBlock(prependPath, denoCacheDir);

    // Attempt 1: ALWAYS run as guest (zero cookies sent even if extension supplied cookies)
    YtDlpAttemptResult res = RunYtDlpAttempt(item, buildCmdLine(L""), envBlock, appDirCopy);

    if (res.pipeError || res.launchError) {
        wipeCookies();
        CleanJobTempDir(jobDir);
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            item->status = ItemStatus::Failed;
            item->statusText = res.pipeError ? L"System pipe error" : L"Process launch error";
            item->errorReason = item->statusText;
            if (m_notifyHwnd) PostMessageW(m_notifyHwnd, WM_AVD_ITEM_FINISHED, (WPARAM)item->id, 0);
        }
        ProcessQueue();
        return;
    }

    // Attempt 2 (Optional, 1-shot safety guard + anti-bot serialization & 5s cooldown):
    // ONLY retry with browser session cookies if Attempt 1 failed due to a restriction/login error.
    // Strictly 1 cookie download runs at a time with a 5-second cooldown between them.
    // If Attempt 2 also fails, STOP immediately and NEVER retry again with those cookies.
    bool usedSessionRetry = false;
    bool attempt1WasRestriction = false;
    if (!res.cancelled && res.exitCode != 0) {
        attempt1WasRestriction = IsAuthOrRestrictionFailure(res.logOutput, res.errorReason);
        if (attempt1WasRestriction && !sessionCookiesCopy.empty() && !cookieRetryAlreadyDone) {
            // Wait for exclusive cookie download slot + 5s anti-bot cooldown BEFORE writing cookies to disk
            if (!AcquireCookieSessionSlot(item)) {
                wipeCookies();
                res.cancelled = true;
            } else {
                struct CookieSlotGuard {
                    QueueManager* qm;
                    bool released = false;
                    void Release() {
                        if (!released) {
                            released = true;
                            qm->ReleaseCookieSessionSlot();
                        }
                    }
                    ~CookieSlotGuard() { Release(); }
                } slotGuard{this};

                std::wstring cookieFilePath = jobDir + L"\\session_cookies.txt";
                CleanJobTempDir(jobDir);
                Utils::EnsureDirectoryExists(jobDir);

                // Write isolated temporary Netscape cookie file for this single retry only
                bool wroteCookies = false;
                {
                    HANDLE hCookieFile = CreateFileW(cookieFilePath.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
                    if (hCookieFile != INVALID_HANDLE_VALUE) {
                        DWORD written = 0;
                        if (WriteFile(hCookieFile, sessionCookiesCopy.data(), (DWORD)sessionCookiesCopy.size(), &written, NULL) &&
                            written == (DWORD)sessionCookiesCopy.size()) {
                            wroteCookies = true;
                        }
                        CloseHandle(hCookieFile);
                    }
                }

                // Permanently mark 1-shot guard and wipe in-memory cookies BEFORE starting Attempt 2
                {
                    std::lock_guard<std::mutex> lock(m_mutex);
                    item->cookieRetryAttempted = true;
                }
                wipeCookies();

                if (wroteCookies) {
                    {
                        std::lock_guard<std::mutex> lock(m_mutex);
                        item->statusText = L"Auth Retry";
                        item->speedEtaStr = L"Retrying once with browser session...";
                        item->errorReason.clear();
                        item->stagedPath.clear();
                        item->stagedFiles.clear();
                        item->partLabel.clear();
                        item->playlistIndex = 0;
                        item->playlistCount = 0;
                        item->progress = 0.0f;
                        item->logOutput += L"\r\n[AVD Session] Guest access was restricted. Retrying once with browser session cookies...\r\n";
                        if (m_notifyHwnd) {
                            PostMessageW(m_notifyHwnd, WM_AVD_ITEM_UPDATE, (WPARAM)item->id, 0);
                        }
                    }

                    usedSessionRetry = true;
                    res = RunYtDlpAttempt(item, buildCmdLine(cookieFilePath), envBlock, appDirCopy);

                    // Immediately delete temporary cookie file from disk and release exclusive slot (starts 5s cooldown)
                    DeleteFileW(cookieFilePath.c_str());
                    slotGuard.Release();

                    if (res.pipeError || res.launchError) {
                        CleanJobTempDir(jobDir);
                        {
                            std::lock_guard<std::mutex> lock(m_mutex);
                            item->status = ItemStatus::Failed;
                            item->statusText = res.pipeError ? L"System pipe error" : L"Process launch error";
                            item->errorReason = item->statusText;
                            if (m_notifyHwnd) PostMessageW(m_notifyHwnd, WM_AVD_ITEM_FINISHED, (WPARAM)item->id, 0);
                        }
                        ProcessQueue();
                        return;
                    }
                } else {
                    DeleteFileW(cookieFilePath.c_str());
                    slotGuard.Release();
                }
            }
        } else {
            wipeCookies();
        }
    } else {
        // Attempt 1 succeeded or was cancelled: cookies were never written or used; wipe from memory immediately
        wipeCookies();
    }

    DWORD exitCode = res.exitCode;
    std::wstring stagedCandidate = res.stagedCandidate;
    std::vector<std::wstring> recordedStagedFiles = res.recordedStagedFiles;
    bool wasCancelled = res.cancelled;
    int extraCardsCreated = 0;

    if (wasCancelled) {
        CleanJobTempDir(jobDir);
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            item->status = ItemStatus::Cancelled;
            item->statusText = L"Canceled";
            item->partLabel.clear();
            item->progress = 0.0f;
            item->speedEtaStr = L"-";
        }
    } else if (exitCode == 0) {
        // Locate all verified downloaded media files inside isolated jobDir in exact order
        auto isTempPartial = [](const std::wstring& name) -> bool {
            if (_wcsicmp(name.c_str(), L"session_cookies.txt") == 0) return true;
            std::wstring ext = Utils::GetFileExtension(name);
            return (_wcsicmp(ext.c_str(), L".part") == 0 ||
                    _wcsicmp(ext.c_str(), L".ytdl") == 0 ||
                    _wcsicmp(ext.c_str(), L".tmp") == 0);
        };

        auto resolveExistingPath = [&](std::wstring candidate) -> std::wstring {
            if (candidate.empty()) return L"";
            if (Utils::FileExists(candidate)) return candidate;
            if (isTempPartial(candidate)) {
                size_t dot = candidate.find_last_of(L'.');
                if (dot != std::wstring::npos) {
                    std::wstring stripped = candidate.substr(0, dot);
                    if (Utils::FileExists(stripped)) return stripped;
                }
            }
            return L"";
        };

        std::vector<std::wstring> orderedStaged;
        auto appendUniqueStaged = [&](const std::wstring& p) {
            if (p.empty() || !Utils::FileExists(p)) return;
            for (const auto& ex : orderedStaged) {
                if (_wcsicmp(ex.c_str(), p.c_str()) == 0) return;
            }
            orderedStaged.push_back(p);
        };

        // 1. Prefer ordered [AVD_FILE] paths emitted by yt-dlp
        for (const auto& recPath : recordedStagedFiles) {
            appendUniqueStaged(resolveExistingPath(recPath));
        }

        // 2. Scan jobDir alphabetically (avd00001_ < avd00002_, media_00001 < media_00002) for any remaining files
        std::vector<std::wstring> dirFiles;
        std::wstring searchPattern = jobDir + L"\\*";
        WIN32_FIND_DATAW fd;
        HANDLE hFind = FindFirstFileW(searchPattern.c_str(), &fd);
        if (hFind != INVALID_HANDLE_VALUE) {
            do {
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
                    wcscmp(fd.cFileName, L".") != 0 && wcscmp(fd.cFileName, L"..") != 0) {
                    std::wstring foundName = fd.cFileName;
                    if (!isTempPartial(foundName)) {
                        dirFiles.push_back(jobDir + L"\\" + foundName);
                    }
                }
            } while (FindNextFileW(hFind, &fd));
            FindClose(hFind);
        }
        std::sort(dirFiles.begin(), dirFiles.end(), [](const std::wstring& a, const std::wstring& b) {
            return _wcsicmp(a.c_str(), b.c_str()) < 0;
        });
        for (const auto& df : dirFiles) {
            appendUniqueStaged(df);
        }

        // 3. Fallback to last observed stagedCandidate if still empty
        if (orderedStaged.empty()) {
            appendUniqueStaged(resolveExistingPath(stagedCandidate));
        }

        if (orderedStaged.empty()) {
            CleanJobTempDir(jobDir);
            std::lock_guard<std::mutex> lock(m_mutex);
            item->status = ItemStatus::Failed;
            item->statusText = L"Failed (No output file)";
            item->errorReason = L"No output file was downloaded";
            item->partLabel.clear();
            item->progress = 0.0f;
            item->speedEtaStr = L"-";
        } else {
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                item->statusText = (orderedStaged.size() > 1) ? L"Saving files..." : L"Saving file...";
                if (m_notifyHwnd) {
                    PostMessageW(m_notifyHwnd, WM_AVD_ITEM_UPDATE, (WPARAM)item->id, 0);
                }
            }

            DWORD moveErr = 0;
            bool finalized = FinalizeJobFiles(item->id, orderedStaged, safeCustomBase, saveDir, appDirCopy, &extraCardsCreated, &moveErr);
            CleanJobTempDir(jobDir);

            if (!finalized) {
                std::lock_guard<std::mutex> lock(m_mutex);
                item->status = ItemStatus::Failed;
                item->errorReason = L"Failed to save file (code " + std::to_wstring(moveErr) + L")";
                item->statusText = item->errorReason;
                item->partLabel.clear();
                item->progress = 0.0f;
                item->speedEtaStr = L"-";
            }
        }
    } else {
        CleanJobTempDir(jobDir);
        std::lock_guard<std::mutex> lock(m_mutex);
        item->status = ItemStatus::Failed;
        item->partLabel.clear();
        if (usedSessionRetry) {
            std::wstring lowLog = res.logOutput;
            for (wchar_t& c : lowLog) c = towlower(c);
            bool cookieOrAuthFail = IsAuthOrRestrictionFailure(res.logOutput, res.errorReason) ||
                                    lowLog.find(L"loaderror") != std::wstring::npos ||
                                    lowLog.find(L"netscape") != std::wstring::npos ||
                                    lowLog.find(L"cookie") != std::wstring::npos;
            if (cookieOrAuthFail) {
                item->errorReason = L"Session cookies expired or rejected (stopped after 1 retry to protect account)";
            } else if (!item->errorReason.empty()) {
                item->errorReason = L"Session retry failed: " + item->errorReason + L" (stopped for account safety)";
            } else {
                item->errorReason = L"Session retry failed (code " + std::to_wstring(exitCode) + L"; stopped for account safety)";
            }
            item->statusText = L"Failed";
            item->logOutput += L"\r\n[AVD Session] Retry with browser session cookies failed. Download stopped and cookies were discarded (will not retry again to protect your account).\r\n";
        } else if (attempt1WasRestriction && hadInvalidOrExpiredCookies) {
            item->errorReason = L"Restricted video: browser session cookies were expired or invalid (refresh login in browser)";
            item->statusText = L"Failed";
            item->logOutput += L"\r\n[AVD Session] Browser cookies sent for this request were expired or malformed, so AVD did not attempt a session retry.\r\n";
        } else if (!item->errorReason.empty()) {
            item->statusText = item->errorReason;
        } else {
            item->statusText = L"Failed (code " + std::to_wstring(exitCode) + L")";
        }
        item->speedEtaStr = L"-";
    }

    if (m_notifyHwnd) {
        PostMessageW(m_notifyHwnd, WM_AVD_ITEM_FINISHED, (WPARAM)item->id, (LPARAM)extraCardsCreated);
    }

    ProcessQueue();
}

QueueManager::YtDlpAttemptResult QueueManager::RunYtDlpAttempt(const std::shared_ptr<QueueItem>& item, const std::wstring& cmdLine, const std::vector<wchar_t>& envBlock, const std::wstring& appDir) {
    YtDlpAttemptResult result;

    if (item->isCancelled) {
        result.cancelled = true;
        return result;
    }

    SECURITY_ATTRIBUTES sa = { sizeof(sa) };
    sa.bInheritHandle = TRUE;
    sa.lpSecurityDescriptor = NULL;

    HANDLE hReadPipe = NULL;
    HANDLE hWritePipe = NULL;
    if (!CreatePipe(&hReadPipe, &hWritePipe, &sa, 0)) {
        result.pipeError = true;
        return result;
    }
    SetHandleInformation(hReadPipe, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si = { sizeof(si) };
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.hStdOutput = hWritePipe;
    si.hStdError = hWritePipe;
    si.wShowWindow = SW_HIDE;

    PROCESS_INFORMATION pi = { 0 };

    std::vector<wchar_t> cmdBuffer(cmdLine.begin(), cmdLine.end());
    cmdBuffer.push_back(L'\0');

    if (item->isCancelled) {
        CloseHandle(hWritePipe);
        CloseHandle(hReadPipe);
        result.cancelled = true;
        return result;
    }

    // Create a Job Object so Cancel / Shutdown terminates yt-dlp + PyInstaller children + ffmpeg + deno instantaneously
    HANDLE hJob = CreateJobObjectW(NULL, NULL);
    if (hJob != NULL) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli = { 0 };
        jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(hJob, JobObjectExtendedLimitInformation, &jeli, sizeof(jeli));
    }

    BOOL created = CreateProcessW(
        NULL,
        cmdBuffer.data(),
        NULL,
        NULL,
        TRUE,
        CREATE_SUSPENDED | CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT,
        envBlock.empty() ? NULL : const_cast<wchar_t*>(envBlock.data()),
        appDir.c_str(),
        &si,
        &pi
    );
    CloseHandle(hWritePipe);

    if (!created) {
        if (hJob != NULL) CloseHandle(hJob);
        CloseHandle(hReadPipe);
        result.launchError = true;
        return result;
    }

    if (hJob != NULL) {
        if (!AssignProcessToJobObject(hJob, pi.hProcess)) {
            CloseHandle(hJob);
            hJob = NULL;
        }
    }

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        item->hProcess = pi.hProcess;
        item->hJob = hJob;
        item->processId = pi.dwProcessId;
    }

    // If Cancel arrived while CreateProcessW was initializing, kill immediately before resuming
    if (item->isCancelled) {
        if (hJob != NULL) TerminateJobObject(hJob, 1);
        TerminateProcess(pi.hProcess, 1);
    }
    ResumeThread(pi.hThread);

    char buffer[4096];
    DWORD bytesRead = 0;
    std::string lineAccumulator;

    while (ReadFile(hReadPipe, buffer, sizeof(buffer) - 1, &bytesRead, NULL) && bytesRead > 0) {
        if (item->isCancelled) break;
        buffer[bytesRead] = '\0';
        lineAccumulator.append(buffer, bytesRead);

        size_t pos = 0;
        while ((pos = lineAccumulator.find_first_of("\r\n")) != std::string::npos) {
            std::string singleLine = lineAccumulator.substr(0, pos);
            if (pos + 1 < lineAccumulator.size() &&
                lineAccumulator[pos] == '\r' && lineAccumulator[pos + 1] == '\n') {
                pos++;
            }
            lineAccumulator.erase(0, pos + 1);

            if (!singleLine.empty()) {
                int wideLen = MultiByteToWideChar(CP_UTF8, 0, singleLine.c_str(), (int)singleLine.length(), NULL, 0);
                if (wideLen > 0) {
                    std::wstring wLine(wideLen, L'\0');
                    MultiByteToWideChar(CP_UTF8, 0, singleLine.c_str(), (int)singleLine.length(), &wLine[0], wideLen);
                    ParseWorkerLine(wLine, item);
                }
            }
        }
    }

    if (!lineAccumulator.empty() && !item->isCancelled) {
        int wideLen = MultiByteToWideChar(CP_UTF8, 0, lineAccumulator.c_str(), (int)lineAccumulator.length(), NULL, 0);
        if (wideLen > 0) {
            std::wstring wLine(wideLen, L'\0');
            MultiByteToWideChar(CP_UTF8, 0, lineAccumulator.c_str(), (int)lineAccumulator.length(), &wLine[0], wideLen);
            ParseWorkerLine(wLine, item);
        }
    }

    CloseHandle(hReadPipe);

    if (item->isCancelled) {
        if (hJob != NULL) {
            TerminateJobObject(hJob, 1);
        } else {
            TerminateProcessTreeExternal(pi.dwProcessId, NULL, NULL);
        }
        TerminateProcess(pi.hProcess, 1);
    }

    WaitForSingleObject(pi.hProcess, 3000);

    DWORD exitCode = 0;
    GetExitCodeProcess(pi.hProcess, &exitCode);

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        item->hProcess = NULL;
        item->hJob = NULL;
        item->processId = 0;
        result.cancelled = item->isCancelled.load();
        result.stagedCandidate = item->stagedPath;
        result.recordedStagedFiles = item->stagedFiles;
        result.errorReason = item->errorReason;
        result.logOutput = item->logOutput;
    }

    if (hJob != NULL) CloseHandle(hJob);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);

    result.exitCode = exitCode;
    return result;
}

bool QueueManager::FinalizeJobFiles(int itemId, const std::vector<std::wstring>& stagedPaths, const std::wstring& safeCustomBase, const std::wstring& saveDir, const std::wstring& appDir, int* outExtraCardsCreated, DWORD* outSysError) {
    if (outExtraCardsCreated) *outExtraCardsCreated = 0;
    if (outSysError) *outSysError = 0;

    int formatCode = 0;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        bool found = false;
        for (const auto& it : m_items) {
            if (it->id == itemId) {
                formatCode = it->formatCode;
                found = true;
                break;
            }
        }
        if (!found) return false;
    }

    std::vector<std::wstring> existingStaged;
    for (const auto& p : stagedPaths) {
        if (p.empty() || !Utils::FileExists(p)) continue;
        bool dup = false;
        for (const auto& ex : existingStaged) {
            if (_wcsicmp(ex.c_str(), p.c_str()) == 0) {
                dup = true;
                break;
            }
        }
        if (!dup) existingStaged.push_back(p);
    }
    if (existingStaged.empty()) return false;

    std::vector<std::wstring> stagedFilenames;
    stagedFilenames.reserve(existingStaged.size());
    for (const auto& p : existingStaged) {
        stagedFilenames.push_back(Utils::GetFilenameFromPath(p));
    }

    std::vector<std::wstring> preferredNames = BuildMultiFilePreferredNames(stagedFilenames, safeCustomBase, formatCode);

    struct CompletedFileRecord {
        std::wstring preferredName;
        std::wstring finalPath;
        std::wstring finalName;
        std::wstring measuredSize;
        std::wstring mediaInfo;
        bool isAudioOnly = false;
        bool hasProbed = false;
    };

    std::vector<CompletedFileRecord> movedFiles;
    movedFiles.reserve(existingStaged.size());
    DWORD firstMoveErr = 0;

    // Move files, measure exact disk sizes, and probe media info strictly OUTSIDE m_mutex
    for (size_t i = 0; i < existingStaged.size(); ++i) {
        std::wstring finalDestPath;
        std::wstring finalDestName;
        DWORD err = 0;
        int ownerId = (i == 0) ? itemId : -1;
        if (!MoveFileWithoutOverwrite(existingStaged[i], saveDir, preferredNames[i], ownerId, finalDestPath, finalDestName, &err)) {
            if (firstMoveErr == 0) firstMoveErr = err;
            continue;
        }

        CompletedFileRecord rec;
        rec.preferredName = preferredNames[i];
        rec.finalPath = finalDestPath;
        rec.finalName = finalDestName;

        WIN32_FILE_ATTRIBUTE_DATA fad = { 0 };
        if (GetFileAttributesExW(finalDestPath.c_str(), GetFileExInfoStandard, &fad)) {
            unsigned long long bytes = ((unsigned long long)fad.nFileSizeHigh << 32) | fad.nFileSizeLow;
            rec.measuredSize = Utils::FormatFileSize(bytes);
        }

        rec.hasProbed = ProbeFileMediaInfo(finalDestPath, formatCode, appDir, rec.mediaInfo, rec.isAudioOnly);
        movedFiles.push_back(std::move(rec));
    }

    if (movedFiles.empty()) {
        if (outSysError) *outSysError = firstMoveErr;
        return false;
    }

    int total = (int)movedFiles.size();
    std::lock_guard<std::mutex> lock(m_mutex);

    auto primaryIt = m_items.end();
    for (auto it = m_items.begin(); it != m_items.end(); ++it) {
        if ((*it)->id == itemId) {
            primaryIt = it;
            break;
        }
    }
    if (primaryIt == m_items.end()) {
        return false;
    }

    auto primary = *primaryIt;

    auto extractStem = [](const std::wstring& filename) -> std::wstring {
        std::wstring ext = Utils::GetFileExtension(filename);
        return (!ext.empty() && filename.length() > ext.length())
               ? filename.substr(0, filename.length() - ext.length())
               : filename;
    };

    // Update primary card (File 1 of N)
    {
        const auto& rec = movedFiles[0];
        primary->fullPath = rec.finalPath;
        primary->finalFilename = rec.finalName;
        if (!rec.measuredSize.empty()) {
            primary->sizeStr = rec.measuredSize;
        }
        if (rec.hasProbed && !rec.mediaInfo.empty()) {
            primary->mediaInfo = rec.mediaInfo;
            primary->isAudioOnly = rec.isAudioOnly;
        } else if (primary->mediaInfo.empty()) {
            primary->mediaInfo = UpperExtLabel(Utils::GetFileExtension(rec.finalName));
        }

        primary->partLabel.clear();
        // Always reflect exact saved filename with extension (e.g. "video.mp4") on completed cards
        primary->displayTitle = rec.finalName;

        primary->status = ItemStatus::Completed;
        primary->statusText = L"Completed";
        primary->progress = 100.0f;
        primary->speedEtaStr = L"Done";

        std::wstring logSummary = (total > 1)
            ? (L"Download completed successfully (File 1 of " + std::to_wstring(total) + L").\r\n")
            : L"Download completed successfully.\r\n";
        logSummary += L"File: " + primary->finalFilename + L"\r\nLocation: " + primary->fullPath + L"\r\n";
        if (_wcsicmp(rec.finalName.c_str(), rec.preferredName.c_str()) != 0) {
            logSummary += L"Note: Renamed from \"" + rec.preferredName + L"\" to avoid overwriting an existing file.\r\n";
        }
        primary->logOutput = logSummary;
        primary->logOutput.shrink_to_fit();
    }

    // Spawn individual cards for files 2..N right after the primary card
    std::vector<std::shared_ptr<QueueItem>> extras;
    for (int i = 1; i < total; ++i) {
        const auto& rec = movedFiles[i];
        m_nextId++;
        auto extra = std::make_shared<QueueItem>();
        extra->id = m_nextId;
        extra->url = primary->url;
        extra->referer = primary->referer;
        extra->formatStr = primary->formatStr;
        extra->formatCode = primary->formatCode;
        extra->saveDirectory = primary->saveDirectory;
        extra->dateAdded = primary->dateAdded;

        std::wstring finalStem = extractStem(rec.finalName);
        extra->fullPath = rec.finalPath;
        extra->finalFilename = rec.finalName;
        extra->displayTitle = rec.finalName;
        extra->customFilename = finalStem;
        extra->sizeStr = rec.measuredSize.empty() ? L"-" : rec.measuredSize;

        if (rec.hasProbed && !rec.mediaInfo.empty()) {
            extra->mediaInfo = rec.mediaInfo;
            extra->isAudioOnly = rec.isAudioOnly;
        } else {
            extra->mediaInfo = UpperExtLabel(Utils::GetFileExtension(rec.finalName));
            extra->isAudioOnly = (primary->formatCode == 2 || primary->formatCode == 3) ||
                                 IsAudioExtensionW(Utils::GetFileExtension(rec.finalName));
        }

        extra->partLabel.clear();
        extra->status = ItemStatus::Completed;
        extra->statusText = L"Completed";
        extra->progress = 100.0f;
        extra->speedEtaStr = L"Done";

        std::wstring logSummary = L"Download completed successfully (File " + std::to_wstring(i + 1) +
                                  L" of " + std::to_wstring(total) + L").\r\n" +
                                  L"File: " + extra->finalFilename + L"\r\nLocation: " + extra->fullPath + L"\r\n";
        if (_wcsicmp(rec.finalName.c_str(), rec.preferredName.c_str()) != 0) {
            logSummary += L"Note: Renamed from \"" + rec.preferredName + L"\" to avoid overwriting an existing file.\r\n";
        }
        extra->logOutput = logSummary;
        extra->logOutput.shrink_to_fit();

        extras.push_back(std::move(extra));
    }

    if (!extras.empty()) {
        m_items.insert(primaryIt + 1, extras.begin(), extras.end());
    }

    if (outExtraCardsCreated) {
        *outExtraCardsCreated = (int)extras.size();
    }
    return true;
}
