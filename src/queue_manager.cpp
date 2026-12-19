#include "queue_manager.h"
#include "utils.h"
#include <sstream>
#include <iostream>
#include <algorithm>

QueueManager::QueueManager() {
}

QueueManager::~QueueManager() {
    std::lock_guard<std::mutex> lock(m_mutex);
    for (auto& item : m_items) {
        if (item->status == ItemStatus::Downloading) {
            item->isCancelled = true;
            if (item->hProcess != NULL) {
                if (item->processId != 0) {
                    std::wstring killCmd = L"taskkill /F /T /PID " + std::to_wstring(item->processId);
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
                TerminateProcess(item->hProcess, 1);
            }
        }
    }
}

void QueueManager::Init(HWND notifyHwnd, const std::wstring& appDir) {
    m_notifyHwnd = notifyHwnd;
    m_appDir = appDir;

    // Ensure temp folders exist inside application folder
    std::wstring tempDir = m_appDir + L"\\temp";
    Utils::EnsureDirectoryExists(tempDir);
    Utils::EnsureDirectoryExists(tempDir + L"\\deno");

    CleanOrphanedTempFiles();
}

void QueueManager::CleanOrphanedTempFiles() {
    // Clean up partial downloads or leftover temp files in app temp folder
    std::wstring tempDir = m_appDir + L"\\temp";
    std::wstring searchPattern = tempDir + L"\\*.*";
    WIN32_FIND_DATAW fd;
    HANDLE hFind = FindFirstFileW(searchPattern.c_str(), &fd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                std::wstring filePath = tempDir + L"\\" + fd.cFileName;
                DeleteFileW(filePath.c_str());
            }
        } while (FindNextFileW(hFind, &fd));
        FindClose(hFind);
    }
}

void QueueManager::SetMaxConcurrent(int maxConcurrent) {
    m_maxConcurrent = (maxConcurrent < 1) ? 1 : (maxConcurrent > 8 ? 8 : maxConcurrent);
    ProcessQueue();
}

int QueueManager::AddItem(const std::wstring& url, const std::wstring& customFilename, int formatCode, const std::wstring& saveDir) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_nextId++;

    auto item = std::make_shared<QueueItem>();
    item->id = m_nextId;
    item->url = url;
    item->customFilename = customFilename;
    item->formatCode = formatCode;
    item->saveDirectory = saveDir;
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
    DWORD pidToKill = 0;

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (auto& item : m_items) {
            if (item->id == itemId) {
                if (item->status == ItemStatus::Downloading) {
                    item->isCancelled = true;
                    item->statusText = L"Cancelling...";
                    hProcToKill = item->hProcess;
                    pidToKill = item->processId;
                    if (m_notifyHwnd) {
                        PostMessageW(m_notifyHwnd, WM_AVD_ITEM_UPDATE, (WPARAM)item->id, 0);
                    }
                } else if (item->status == ItemStatus::Queued) {
                    item->status = ItemStatus::Cancelled;
                    item->statusText = L"Cancelled";
                    item->isCancelled = true;
                    if (m_notifyHwnd) {
                        PostMessageW(m_notifyHwnd, WM_AVD_ITEM_UPDATE, (WPARAM)item->id, 0);
                    }
                }
                break;
            }
        }
    }

    // Kill process tree OUTSIDE the lock to prevent deadlock with UI thread or WorkerThread
    if (pidToKill != 0) {
        std::wstring killCmd = L"taskkill /F /T /PID " + std::to_wstring(pidToKill);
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
    if (hProcToKill != NULL) {
        TerminateProcess(hProcToKill, 1);
    }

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
                item->progress = 0.0f;
                item->speedEtaStr = L"-";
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
    DWORD pidToKill = 0;

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (auto it = m_items.begin(); it != m_items.end(); ++it) {
            if ((*it)->id == itemId) {
                target = *it;
                if (target->status == ItemStatus::Downloading) {
                    target->isCancelled = true;
                    hProcToKill = target->hProcess;
                    pidToKill = target->processId;
                }
                m_items.erase(it);
                m_items.shrink_to_fit();
                break;
            }
        }
    }

    // Terminate process tree OUTSIDE the lock
    if (pidToKill != 0) {
        std::wstring killCmd = L"taskkill /F /T /PID " + std::to_wstring(pidToKill);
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
    if (hProcToKill != NULL) {
        TerminateProcess(hProcToKill, 1);
    }

    if (target && deleteFileFromDisk) {
        if (!target->fullPath.empty() && Utils::FileExists(target->fullPath)) {
            DeleteFileW(target->fullPath.c_str());
        }
    }

    if (target) {
        target->logOutput.clear();
        target->logOutput.shrink_to_fit();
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
            if (safeName.empty() || (safeName == L"video1" && newName != L"video1" && Utils::Trim(newName).empty())) {
                if (outErrorReason) *outErrorReason = L"The filename contains no valid characters (a-z, A-Z, 0-9).";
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
                std::wstring finalName = safeName;
                std::wstring inputExt = Utils::GetFileExtension(finalName);
                if (!ext.empty()) {
                    if (_wcsicmp(inputExt.c_str(), ext.c_str()) != 0) {
                        if (!inputExt.empty()) {
                            finalName = finalName.substr(0, finalName.length() - inputExt.length());
                        }
                        finalName += ext;
                    }
                }

                std::wstring newFullPath = item->saveDirectory + L"\\" + finalName;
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
        item->fullPath = h.fullPath;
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

    if (m_isPaused) {
        if (m_notifyHwnd) {
            PostMessageW(m_notifyHwnd, WM_AVD_QUEUE_STATE, (WPARAM)activeCount, (LPARAM)queuedCount);
        }
        return; // When paused, allow currently downloading items to finish, but do not dispatch new ones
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

void QueueManager::ParseWorkerLine(const std::wstring& line, std::shared_ptr<QueueItem> item) {
    std::lock_guard<std::mutex> lock(m_mutex);

    // Only log non-progress lines or final completion to avoid giant log files
    // Memory protection: Cap in-memory log to 16KB with sliding window trimming
    bool isProgressLine = (line.find(L"[download]") != std::wstring::npos && line.find(L"%") != std::wstring::npos && line.find(L"100%") == std::wstring::npos);
    if (!isProgressLine) {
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
    // e.g. ERROR: [youtube] ...: HTTP Error 429: Too Many Requests
    // e.g. ERROR: ...: HTTP Error 403: Forbidden
    if (line.find(L"ERROR:") != std::wstring::npos) {
        if (line.find(L"Unsupported URL") != std::wstring::npos || line.find(L"is not a valid URL") != std::wstring::npos) {
            item->errorReason = L"Unsupported site/link";
        } else if (line.find(L"429") != std::wstring::npos || line.find(L"Too Many Requests") != std::wstring::npos) {
            item->errorReason = L"Blocked (HTTP 429: Rate limited)";
        } else if (line.find(L"403") != std::wstring::npos || line.find(L"Forbidden") != std::wstring::npos) {
            item->errorReason = L"Blocked (HTTP 403: Forbidden)";
        } else if (line.find(L"404") != std::wstring::npos || line.find(L"Not Found") != std::wstring::npos) {
            item->errorReason = L"Video Not Found (404)";
        } else if (line.find(L"503") != std::wstring::npos || line.find(L"500") != std::wstring::npos) {
            item->errorReason = L"Server Down / Unavailable";
        } else if (line.find(L"getaddrinfo failed") != std::wstring::npos ||
                   line.find(L"Connection reset") != std::wstring::npos ||
                   line.find(L"timed out") != std::wstring::npos ||
                   line.find(L"Network is unreachable") != std::wstring::npos) {
            item->errorReason = L"Connection lost / Network error";
        } else if (line.find(L"Private video") != std::wstring::npos || line.find(L"Sign in") != std::wstring::npos) {
            item->errorReason = L"Private / Restricted media";
        } else if (line.find(L"No video formats") != std::wstring::npos) {
            item->errorReason = L"No video formats found";
        } else {
            size_t errPos = line.find(L"ERROR:");
            std::wstring shortErr = Utils::Trim(line.substr(errPos + 6));
            if (shortErr.length() > 35) shortErr = shortErr.substr(0, 32) + L"...";
            item->errorReason = shortErr;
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
                    std::wstring eta = Utils::Trim(rest.substr(etaPos + 3));
                    item->speedEtaStr = speed + L" (" + eta + L")";
                } else {
                    item->speedEtaStr = Utils::Trim(rest.substr(atPos + 2));
                }
            }
        } catch (...) {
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
            std::wstring fname = StripPartExtension(Utils::GetFilenameFromPath(dest));
            item->finalFilename = fname;
            item->fullPath = item->saveDirectory + L"\\" + fname;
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
                std::wstring movedDest = line.substr(pathStart, pathEnd - pathStart);
                std::wstring fname = StripPartExtension(Utils::GetFilenameFromPath(movedDest));
                item->fullPath = item->saveDirectory + L"\\" + fname;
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
        std::wstring fullPath = Utils::Trim(line.substr(avdPos + 11));
        if (!fullPath.empty()) {
            std::wstring fname = StripPartExtension(Utils::GetFilenameFromPath(fullPath));
            item->fullPath = item->saveDirectory + L"\\" + fname;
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
    // 1. Safety check: Verify yt-dlp.exe, deno.exe, and ffmpeg.exe exist before doing anything
    std::wstring missing;
    if (!Utils::CheckPrerequisites(m_appDir, missing)) {
        item->status = ItemStatus::Failed;
        item->statusText = L"Error: Missing prerequisites";
        item->errorReason = L"Missing components (yt-dlp/deno/ffmpeg)";
        item->logOutput = L"AVD Prerequisite Error:\n"
                          L"Required component(s) are missing from both the program folder and system PATH:\n"
                          + missing +
                          L"\nPlease place them into the AVD folder or install them to your system PATH.\n";
        if (m_notifyHwnd) {
            PostMessageW(m_notifyHwnd, WM_AVD_ITEM_FINISHED, (WPARAM)item->id, 0);
        }
        return;
    }

    auto ytdlpComp = Utils::ResolveComponent(m_appDir, L"yt-dlp.exe");
    auto denoComp = Utils::ResolveComponent(m_appDir, L"deno.exe");
    auto ffmpegComp = Utils::ResolveComponent(m_appDir, L"ffmpeg.exe");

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

    // Clean save directory path (no trailing slashes)
    std::wstring saveDir = item->saveDirectory;
    while (!saveDir.empty() && (saveDir.back() == L'\\' || saveDir.back() == L'/')) {
        saveDir.pop_back();
    }
    Utils::EnsureDirectoryExists(saveDir);

    // App internal temp directory (for .part files, .m3u8 chunks, deno cache)
    std::wstring tempDir = m_appDir + L"\\temp";
    Utils::EnsureDirectoryExists(tempDir);
    std::wstring denoCacheDir = tempDir + L"\\deno";
    Utils::EnsureDirectoryExists(denoCacheDir);

    std::wstring outputFilenameTemplate;
    if (!item->customFilename.empty()) {
        std::wstring safeName = Utils::SanitizeFilename(item->customFilename);
        outputFilenameTemplate = L"\"" + safeName + L".%(ext)s\"";
        item->finalFilename = safeName;
    } else {
        outputFilenameTemplate = L"\"%(title)s.%(ext)s\"";
    }

    // URL sanitization (strip quotes, newlines)
    std::wstring safeUrl = item->url;
    safeUrl.erase(std::remove(safeUrl.begin(), safeUrl.end(), L'\"'), safeUrl.end());
    safeUrl.erase(std::remove(safeUrl.begin(), safeUrl.end(), L'\r'), safeUrl.end());
    safeUrl.erase(std::remove(safeUrl.begin(), safeUrl.end(), L'\n'), safeUrl.end());

    // Safe stream options compatible across all sites and yt-dlp versions
    // --restrict-filenames ensures output filenames only contain universal ASCII characters
    std::wstring streamOptions = L"--retries 10 --fragment-retries 10 --restrict-filenames ";

    // -P home:<saveDir> -P temp:<tempDir> routes all fragments and temp files into AVD\temp!
    std::wstring pathArgs = L"-P \"home:" + saveDir + L"\" -P \"temp:" + tempDir + L"\" ";

    std::wstring cmdLine = L"\"" + ytdlpExe + L"\" --no-overwrites --progress --newline --no-mtime "
                         + streamOptions
                         + L"--print \"after_move:[AVD_FILE] %(filepath)s\" "
                         + denoArg + ffmpegArg + formatArgs + pathArgs + L"-o " + outputFilenameTemplate + L" \"" + safeUrl + L"\"";

    if (item->isCancelled) {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            item->status = ItemStatus::Cancelled;
            item->statusText = L"Cancelled";
            if (m_notifyHwnd) PostMessageW(m_notifyHwnd, WM_AVD_ITEM_FINISHED, (WPARAM)item->id, 0);
        }
        ProcessQueue();
        return;
    }

    SECURITY_ATTRIBUTES sa = { sizeof(sa) };
    sa.bInheritHandle = TRUE;
    sa.lpSecurityDescriptor = NULL;

    HANDLE hReadPipe = NULL;
    HANDLE hWritePipe = NULL;
    if (!CreatePipe(&hReadPipe, &hWritePipe, &sa, 0)) {
        item->status = ItemStatus::Failed;
        item->statusText = L"System pipe error";
        if (m_notifyHwnd) PostMessageW(m_notifyHwnd, WM_AVD_ITEM_FINISHED, (WPARAM)item->id, 0);
        ProcessQueue();
        return;
    }
    SetHandleInformation(hReadPipe, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si = { sizeof(si) };
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.hStdOutput = hWritePipe;
    si.hStdError = hWritePipe;
    si.wShowWindow = SW_HIDE;

    PROCESS_INFORMATION pi = { 0 };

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

    std::vector<wchar_t> cmdBuffer(cmdLine.begin(), cmdLine.end());
    cmdBuffer.push_back(L'\0');

    if (item->isCancelled) {
        CloseHandle(hWritePipe);
        CloseHandle(hReadPipe);
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            item->status = ItemStatus::Cancelled;
            item->statusText = L"Cancelled";
            if (m_notifyHwnd) PostMessageW(m_notifyHwnd, WM_AVD_ITEM_FINISHED, (WPARAM)item->id, 0);
        }
        ProcessQueue();
        return;
    }

    BOOL created = CreateProcessW(
        NULL,
        cmdBuffer.data(),
        NULL,
        NULL,
        TRUE,
        CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT,
        envBlock.empty() ? NULL : envBlock.data(),
        m_appDir.c_str(),
        &si,
        &pi
    );
    CloseHandle(hWritePipe);

    if (!created) {
        CloseHandle(hReadPipe);
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            item->status = ItemStatus::Failed;
            item->statusText = L"Process launch error";
            if (m_notifyHwnd) PostMessageW(m_notifyHwnd, WM_AVD_ITEM_FINISHED, (WPARAM)item->id, 0);
        }
        ProcessQueue();
        return;
    }

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        item->hProcess = pi.hProcess;
        item->processId = pi.dwProcessId;
    }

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

    // If cancelled during streaming, ensure child processes are terminated so WaitForSingleObject doesn't hang
    if (item->isCancelled) {
        if (pi.dwProcessId != 0) {
            std::wstring killCmd = L"taskkill /F /T /PID " + std::to_wstring(pi.dwProcessId);
            STARTUPINFOW si = { sizeof(si) };
            si.dwFlags = STARTF_USESHOWWINDOW;
            si.wShowWindow = SW_HIDE;
            PROCESS_INFORMATION pKill = { 0 };
            std::vector<wchar_t> cmdBuf(killCmd.begin(), killCmd.end());
            cmdBuf.push_back(L'\0');
            if (CreateProcessW(NULL, cmdBuf.data(), NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pKill)) {
                WaitForSingleObject(pKill.hProcess, 1000);
                CloseHandle(pKill.hProcess);
                CloseHandle(pKill.hThread);
            }
        }
        TerminateProcess(pi.hProcess, 1);
    }

    WaitForSingleObject(pi.hProcess, 3000);

    DWORD exitCode = 0;
    GetExitCodeProcess(pi.hProcess, &exitCode);

    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        item->hProcess = NULL;
        item->processId = 0;

        if (item->isCancelled) {
            item->status = ItemStatus::Cancelled;
            item->statusText = L"Cancelled";
            item->speedEtaStr = L"-";
        } else if (exitCode == 0) {
            item->status = ItemStatus::Completed;
            item->statusText = L"Completed";
            item->progress = 100.0f;
            item->speedEtaStr = L"Done";

            if (item->fullPath.empty() || !Utils::FileExists(item->fullPath)) {
                // Check if .part or .ytdl was left on the path
                if (!item->fullPath.empty()) {
                    std::wstring stripped = item->fullPath;
                    if (stripped.length() > 5 && _wcsicmp(stripped.substr(stripped.length() - 5).c_str(), L".part") == 0) {
                        stripped = stripped.substr(0, stripped.length() - 5);
                    } else if (stripped.length() > 5 && _wcsicmp(stripped.substr(stripped.length() - 5).c_str(), L".ytdl") == 0) {
                        stripped = stripped.substr(0, stripped.length() - 5);
                    }
                    if (Utils::FileExists(stripped)) {
                        item->fullPath = stripped;
                        item->finalFilename = Utils::GetFilenameFromPath(stripped);
                    }
                }

                // If still not found, search with sanitized customFilename pattern
                if (!Utils::FileExists(item->fullPath) && !item->customFilename.empty()) {
                    std::wstring searchPattern = item->saveDirectory + L"\\" + item->customFilename + L".*";
                    WIN32_FIND_DATAW fd;
                    HANDLE hFind = FindFirstFileW(searchPattern.c_str(), &fd);
                    if (hFind != INVALID_HANDLE_VALUE) {
                        do {
                            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
                                wcscmp(fd.cFileName, L".") != 0 && wcscmp(fd.cFileName, L"..") != 0) {
                                std::wstring foundName = fd.cFileName;
                                if (foundName.length() <= 5 || _wcsicmp(foundName.substr(foundName.length() - 5).c_str(), L".part") != 0) {
                                    item->finalFilename = foundName;
                                    item->fullPath = item->saveDirectory + L"\\" + foundName;
                                    break;
                                }
                            }
                        } while (FindNextFileW(hFind, &fd));
                        FindClose(hFind);
                    }
                }

                // If still not found, search with finalFilename
                if (!Utils::FileExists(item->fullPath) && !item->finalFilename.empty() && item->finalFilename != L".") {
                    std::wstring candidate = item->saveDirectory + L"\\" + item->finalFilename;
                    if (Utils::FileExists(candidate)) {
                        item->fullPath = candidate;
                    }
                }
            }

            // Sync displayTitle so UI and final file name on disk match perfectly
            if (!item->finalFilename.empty()) {
                if (item->displayTitle == item->url || item->displayTitle.empty()) {
                    item->displayTitle = item->finalFilename;
                }
            }

            // Reclaim memory: Discard verbose yt-dlp logs and keep a clean summary of the verified destination file
            item->logOutput = L"Download completed successfully.\r\nFile: " + item->finalFilename +
                              L"\r\nLocation: " + item->fullPath + L"\r\n";
            item->logOutput.shrink_to_fit();
        } else {
            item->status = ItemStatus::Failed;
            if (!item->errorReason.empty()) {
                item->statusText = item->errorReason;
            } else {
                item->statusText = L"Failed (code " + std::to_wstring(exitCode) + L")";
            }
            item->speedEtaStr = L"-";
        }
    }

    if (m_notifyHwnd) {
        PostMessageW(m_notifyHwnd, WM_AVD_ITEM_FINISHED, (WPARAM)item->id, 0);
    }

    ProcessQueue();
}
