#pragma once

#include <windows.h>
#include <string>
#include <vector>

struct AppConfig {
    std::wstring downloadFolder;
    bool useDefaultFolder = true; // Use default downloads folder checkbox
    int format = 0;              // 0 = Auto (Best), 1 = Video (MP4), 2 = Audio (MP3), 3 = Audio (Lossless/Best)
    bool acceptCtrlV = true;     // Auto-queue on Ctrl+V
    bool autonaming = false;     // Autonaming enabled
    std::wstring autonameValue = L"video1"; // Default autoname counter / prefix
    int maxConcurrent = 1;       // Simultaneous downloads limit (Default: 1 Sequential for anti-bot safety)
    bool autoCheckUpdates = false; // Auto-check for updates (default: false for security / anti-MITM)
    bool queuePaused = false;    // Queue paused state (persisted across restarts)
};

struct HistoryItem {
    int id = 0;
    std::wstring date;
    std::wstring filename;
    std::wstring format;
    std::wstring mediaInfo;
    std::wstring status;
    std::wstring url;
    std::wstring fullPath;
    std::wstring sizeStr;
};

class ConfigManager {
public:
    ConfigManager();

    // App config (config.ini)
    void LoadConfig();
    void SaveConfig();
    AppConfig& GetConfig() { return m_config; }

    // History (history.ini)
    std::vector<HistoryItem> LoadHistory();
    void AddHistoryItem(const HistoryItem& item);
    void SaveAllHistory(const std::vector<HistoryItem>& items);
    void ClearHistory();

    const std::wstring& GetConfigPath() const { return m_configPath; }
    const std::wstring& GetHistoryPath() const { return m_historyPath; }
    const std::wstring& GetAppDir() const { return m_appDir; }
    const std::wstring& GetDefaultDownloadFolder() const { return m_defaultDownloadFolder; }

private:
    std::wstring m_appDir;
    std::wstring m_configPath;
    std::wstring m_historyPath;
    std::wstring m_defaultDownloadFolder;
    AppConfig m_config;
};
