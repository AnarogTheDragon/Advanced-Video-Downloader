#include "config.h"
#include "utils.h"
#include <fstream>
#include <sstream>

ConfigManager::ConfigManager() {
    m_appDir = Utils::GetAppDir();
    m_configPath = m_appDir + L"\\config.ini";
    m_historyPath = m_appDir + L"\\history.ini";
    m_defaultDownloadFolder = m_appDir + L"\\Downloads";
}

void ConfigManager::LoadConfig() {
    // If config.ini was removed or doesn't exist yet, preserve in-memory defaults
    if (!Utils::FileExists(m_configPath)) {
        m_config.useDefaultFolder = true;
        m_config.downloadFolder = m_defaultDownloadFolder;
        m_config.format = 0;
        m_config.acceptCtrlV = true;
        m_config.autonaming = false;
        m_config.autonameValue = L"video1";
        m_config.maxConcurrent = 1;
        m_config.autoCheckUpdates = false;
        m_config.queuePaused = false;
        SaveConfig();
        return;
    }

    wchar_t buf[MAX_PATH] = { 0 };

    // UseDefaultFolder (default: 1)
    int useDef = GetPrivateProfileIntW(L"Settings", L"UseDefaultFolder", 1, m_configPath.c_str());
    m_config.useDefaultFolder = (useDef != 0);

    // Download Folder
    GetPrivateProfileStringW(L"Settings", L"DownloadFolder", L"", buf, MAX_PATH, m_configPath.c_str());
    std::wstring folder = Utils::NormalizePath(buf);

    // Validate folder: reset if contains impossible/illegal chars or cannot exist
    bool folderValid = !folder.empty() && (folder.find_first_of(L"*?<>|\"") == std::wstring::npos);
    if (!folderValid || !Utils::EnsureDirectoryExists(folder)) {
        folder = m_defaultDownloadFolder;
        Utils::EnsureDirectoryExists(folder);
        m_config.useDefaultFolder = true;
    }

    // Case-insensitive check: if path matches default folder in any case, bind to default
    if (m_config.useDefaultFolder || Utils::PathsEqual(folder, m_defaultDownloadFolder)) {
        m_config.downloadFolder = m_defaultDownloadFolder;
        m_config.useDefaultFolder = true;
    } else {
        m_config.downloadFolder = folder;
    }

    // Format: 0 = Auto (Default!), 1 = MP4, 2 = MP3, 3 = Audio Lossless
    // Reset impossible/broken values to 0
    int fmt = GetPrivateProfileIntW(L"Settings", L"Format", 0, m_configPath.c_str());
    if (fmt < 0 || fmt > 3) {
        fmt = 0;
    }
    m_config.format = fmt;

    // Accept Ctrl+V (0 or 1)
    int ctrlv = GetPrivateProfileIntW(L"Settings", L"AcceptCtrlV", 1, m_configPath.c_str());
    m_config.acceptCtrlV = (ctrlv != 0);

    // Autonaming (0 or 1)
    int autoName = GetPrivateProfileIntW(L"Settings", L"Autonaming", 0, m_configPath.c_str());
    m_config.autonaming = (autoName != 0);

    // Autonaming Value: sanitize and bound length (default: "video1")
    GetPrivateProfileStringW(L"Settings", L"AutonameValue", L"video1", buf, MAX_PATH, m_configPath.c_str());
    std::wstring autoVal = Utils::Trim(buf);
    autoVal = Utils::SanitizeFilename(autoVal);
    if (autoVal.empty() || autoVal.length() > 150) {
        autoVal = L"video1";
    }
    m_config.autonameValue = autoVal;

    // Max Concurrent: must be 1 to 8, default & reset impossible values to 1 (Sequential)
    int maxConc = GetPrivateProfileIntW(L"Settings", L"MaxConcurrent", 1, m_configPath.c_str());
    if (maxConc < 1 || maxConc > 8) {
        maxConc = 1;
    }
    m_config.maxConcurrent = maxConc;

    // AutoCheckUpdates: default 0 (disabled by default for security / anti-MITM protection)
    int autoUpd = GetPrivateProfileIntW(L"Settings", L"AutoCheckUpdates", 0, m_configPath.c_str());
    m_config.autoCheckUpdates = (autoUpd != 0);

    // QueuePaused: default 0 (active queue by default)
    int qPaused = GetPrivateProfileIntW(L"Settings", L"QueuePaused", 0, m_configPath.c_str());
    m_config.queuePaused = (qPaused != 0);
}

void ConfigManager::SaveConfig() {
    if (m_config.useDefaultFolder || Utils::PathsEqual(m_config.downloadFolder, m_defaultDownloadFolder)) {
        m_config.downloadFolder = m_defaultDownloadFolder;
        m_config.useDefaultFolder = true;
    }

    if (!Utils::EnsureDirectoryExists(m_config.downloadFolder)) {
        m_config.downloadFolder = m_defaultDownloadFolder;
        m_config.useDefaultFolder = true;
        Utils::EnsureDirectoryExists(m_config.downloadFolder);
    }

    WritePrivateProfileStringW(L"Settings", L"UseDefaultFolder", m_config.useDefaultFolder ? L"1" : L"0", m_configPath.c_str());
    WritePrivateProfileStringW(L"Settings", L"DownloadFolder", m_config.downloadFolder.c_str(), m_configPath.c_str());
    WritePrivateProfileStringW(L"Settings", L"Format", std::to_wstring(m_config.format).c_str(), m_configPath.c_str());
    WritePrivateProfileStringW(L"Settings", L"AcceptCtrlV", m_config.acceptCtrlV ? L"1" : L"0", m_configPath.c_str());
    WritePrivateProfileStringW(L"Settings", L"Autonaming", m_config.autonaming ? L"1" : L"0", m_configPath.c_str());
    std::wstring autoVal = Utils::Trim(m_config.autonameValue);
    if (autoVal.empty()) {
        autoVal = L"video1";
        m_config.autonameValue = autoVal;
    }
    WritePrivateProfileStringW(L"Settings", L"AutonameValue", m_config.autonameValue.c_str(), m_configPath.c_str());
    WritePrivateProfileStringW(L"Settings", L"MaxConcurrent", std::to_wstring(m_config.maxConcurrent).c_str(), m_configPath.c_str());
    WritePrivateProfileStringW(L"Settings", L"AutoCheckUpdates", m_config.autoCheckUpdates ? L"1" : L"0", m_configPath.c_str());
    WritePrivateProfileStringW(L"Settings", L"QueuePaused", m_config.queuePaused ? L"1" : L"0", m_configPath.c_str());
    WritePrivateProfileStringW(NULL, NULL, NULL, m_configPath.c_str()); // Flush INI buffer to disk
}

std::vector<HistoryItem> ConfigManager::LoadHistory() {
    std::vector<HistoryItem> items;
    int count = GetPrivateProfileIntW(L"History", L"Count", 0, m_historyPath.c_str());
    if (count <= 0) {
        return items;
    }

    wchar_t buf[2048];
    for (int i = 1; i <= count; ++i) {
        std::wstring section = L"Item_" + std::to_wstring(i);

        HistoryItem item;
        item.id = i;

        GetPrivateProfileStringW(section.c_str(), L"Date", L"", buf, 2048, m_historyPath.c_str());
        item.date = buf;

        GetPrivateProfileStringW(section.c_str(), L"Filename", L"", buf, 2048, m_historyPath.c_str());
        item.filename = buf;

        GetPrivateProfileStringW(section.c_str(), L"Format", L"", buf, 2048, m_historyPath.c_str());
        item.format = buf;

        GetPrivateProfileStringW(section.c_str(), L"MediaInfo", L"", buf, 2048, m_historyPath.c_str());
        item.mediaInfo = buf;

        GetPrivateProfileStringW(section.c_str(), L"Status", L"", buf, 2048, m_historyPath.c_str());
        item.status = buf;

        GetPrivateProfileStringW(section.c_str(), L"URL", L"", buf, 2048, m_historyPath.c_str());
        item.url = buf;

        GetPrivateProfileStringW(section.c_str(), L"FullPath", L"", buf, 2048, m_historyPath.c_str());
        item.fullPath = buf;

        GetPrivateProfileStringW(section.c_str(), L"Size", L"", buf, 2048, m_historyPath.c_str());
        item.sizeStr = buf;

        if ((!item.url.empty() || !item.filename.empty()) &&
            item.filename != L"." && item.fullPath != L"." &&
            !item.fullPath.empty() && item.fullPath.back() != L'.') {
            items.push_back(item);
        }
    }

    return items;
}

void ConfigManager::AddHistoryItem(const HistoryItem& item) {
    int count = GetPrivateProfileIntW(L"History", L"Count", 0, m_historyPath.c_str());
    count++;

    std::wstring section = L"Item_" + std::to_wstring(count);
    WritePrivateProfileStringW(section.c_str(), L"Date", item.date.c_str(), m_historyPath.c_str());
    WritePrivateProfileStringW(section.c_str(), L"Filename", item.filename.c_str(), m_historyPath.c_str());
    WritePrivateProfileStringW(section.c_str(), L"Format", item.format.c_str(), m_historyPath.c_str());
    WritePrivateProfileStringW(section.c_str(), L"MediaInfo", item.mediaInfo.c_str(), m_historyPath.c_str());
    WritePrivateProfileStringW(section.c_str(), L"Status", item.status.c_str(), m_historyPath.c_str());
    WritePrivateProfileStringW(section.c_str(), L"URL", item.url.c_str(), m_historyPath.c_str());
    WritePrivateProfileStringW(section.c_str(), L"FullPath", item.fullPath.c_str(), m_historyPath.c_str());
    WritePrivateProfileStringW(section.c_str(), L"Size", item.sizeStr.c_str(), m_historyPath.c_str());

    WritePrivateProfileStringW(L"History", L"Count", std::to_wstring(count).c_str(), m_historyPath.c_str());
    WritePrivateProfileStringW(NULL, NULL, NULL, m_historyPath.c_str()); // Flush INI buffer to disk
}

void ConfigManager::SaveAllHistory(const std::vector<HistoryItem>& items) {
    DeleteFileW(m_historyPath.c_str());
    int count = (int)items.size();
    WritePrivateProfileStringW(L"History", L"Count", std::to_wstring(count).c_str(), m_historyPath.c_str());

    for (int i = 0; i < count; ++i) {
        std::wstring section = L"Item_" + std::to_wstring(i + 1);
        const auto& item = items[i];
        WritePrivateProfileStringW(section.c_str(), L"Date", item.date.c_str(), m_historyPath.c_str());
        WritePrivateProfileStringW(section.c_str(), L"Filename", item.filename.c_str(), m_historyPath.c_str());
        WritePrivateProfileStringW(section.c_str(), L"Format", item.format.c_str(), m_historyPath.c_str());
        WritePrivateProfileStringW(section.c_str(), L"MediaInfo", item.mediaInfo.c_str(), m_historyPath.c_str());
        WritePrivateProfileStringW(section.c_str(), L"Status", item.status.c_str(), m_historyPath.c_str());
        WritePrivateProfileStringW(section.c_str(), L"URL", item.url.c_str(), m_historyPath.c_str());
        WritePrivateProfileStringW(section.c_str(), L"FullPath", item.fullPath.c_str(), m_historyPath.c_str());
        WritePrivateProfileStringW(section.c_str(), L"Size", item.sizeStr.c_str(), m_historyPath.c_str());
    }
    WritePrivateProfileStringW(NULL, NULL, NULL, m_historyPath.c_str()); // Flush INI buffer to disk
}

void ConfigManager::ClearHistory() {
    DeleteFileW(m_historyPath.c_str());
    WritePrivateProfileStringW(L"History", L"Count", L"0", m_historyPath.c_str());
}
