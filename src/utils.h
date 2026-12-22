#pragma once

#include <windows.h>
#include <string>
#include <vector>

namespace Utils {

// Path and file helpers
std::wstring GetAppDir();
std::wstring GetCurrentExePath();
std::wstring GetParentDir(const std::wstring& path);
bool FileExists(const std::wstring& path);
bool DirectoryExists(const std::wstring& path);
bool EnsureDirectoryExists(const std::wstring& path);
void DeleteDirectoryRecursive(const std::wstring& dirPath);
bool IsPathInsideDirectory(const std::wstring& childPath, const std::wstring& parentDir);
bool ValidatePEExecutable(const std::wstring& filePath, bool requireX64 = false);
bool ValidateZipFile(const std::wstring& filePath);
std::wstring GetFileExtension(const std::wstring& path);
std::wstring EnsureFileExtension(const std::wstring& filename, const std::wstring& ext);
std::wstring StripFileExtension(const std::wstring& filename, const std::wstring& ext);
bool IsKnownMediaExtension(const std::wstring& ext);
std::wstring GetFilenameFromPath(const std::wstring& path);
std::wstring NormalizePath(const std::wstring& path);
bool PathsEqual(const std::wstring& p1, const std::wstring& p2);
std::wstring ReadTextFile(const std::wstring& filePath);
std::wstring BrowseForFile(HWND owner, const wchar_t* filter, const std::wstring& title);

// String helpers
std::wstring Trim(const std::wstring& str);
std::wstring ValidateAndSanitizeUrl(const std::wstring& raw);
std::vector<std::wstring> ExtractAllUrls(const std::wstring& text);
std::wstring SanitizeFilename(const std::wstring& name);
std::wstring ExtractCleanTitleFromUrl(const std::wstring& url);
bool IsSameUrl(const std::wstring& u1, const std::wstring& u2);

// Smart Autonaming helpers
std::wstring PrepareInitialAutoname(const std::wstring& raw);
std::wstring IncrementAutoname(const std::wstring& current);
std::wstring IncrementCounter(const std::wstring& current); // Alias for IncrementAutoname

// Clipboard helpers
std::wstring GetClipboardTextSafe(HWND hwnd, size_t maxChars = 65536);
bool SetClipboardTextSafe(HWND hwnd, const std::wstring& text);

// Isolated environment block generator (strictly read-only, never modifies host process PATH)
std::vector<wchar_t> BuildChildEnvironmentBlock(const std::wstring& prependPath, const std::wstring& denoDir);

// Date & Time
std::wstring GetCurrentDateTimeString();

// Dialogs
std::wstring BrowseForFolder(HWND owner, const std::wstring& initialDir);

// Formatting helpers
std::wstring FormatFileSize(unsigned long long bytes);

// Component resolution (Program folder priority over system PATH)
struct ResolvedComponent {
    std::wstring name;            // e.g. L"yt-dlp.exe"
    std::wstring path;            // Chosen executable path (program folder if available, else PATH)
    std::wstring parentDir;       // Containing directory of the chosen binary
    std::wstring programPath;     // Path in program folder or subfolder (or empty)
    std::wstring systemPath;      // Path in system PATH (or empty)
    bool found = false;           // Found in either
    bool inProgramFolder = false; // Found inside appDir (root or subfolder)
    bool isSubfolder = false;     // Found specifically inside a subfolder of appDir
    bool inSystemPath = false;    // Found in system PATH
    bool hasBoth = false;         // Found both in appDir and in system PATH
    int candidateCount = 0;       // Total copies found inside appDir hierarchy
};

ResolvedComponent ResolveComponent(const std::wstring& appDir, const std::wstring& exeName);

// Prerequisites verification (yt-dlp.exe, deno.exe, ffmpeg.exe)
bool CheckPrerequisites(const std::wstring& appDir, std::wstring& outMissing);

// Windows Path and Naming Bug Inspector
enum class PathIssueSeverity {
    Warning,
    Error
};

struct PathIssue {
    PathIssueSeverity severity;
    std::wstring ruleName;
    std::wstring description;
    std::wstring suggestion;
};

struct PathValidationResult {
    std::wstring targetPath;
    bool isDirectory = false;
    std::vector<PathIssue> issues;

    bool HasErrors() const {
        for (const auto& issue : issues) {
            if (issue.severity == PathIssueSeverity::Error) return true;
        }
        return false;
    }

    bool HasWarnings() const {
        for (const auto& issue : issues) {
            if (issue.severity == PathIssueSeverity::Warning) return true;
        }
        return false;
    }

    std::wstring FormatReport() const;
};

struct AppEnvironmentHealth {
    PathValidationResult exeResult;
    PathValidationResult appDirResult;
    PathValidationResult downloadFolderResult;

    bool HasErrors() const {
        return exeResult.HasErrors() || appDirResult.HasErrors() || downloadFolderResult.HasErrors();
    }

    bool HasWarnings() const {
        return exeResult.HasWarnings() || appDirResult.HasWarnings() || downloadFolderResult.HasWarnings();
    }

    std::wstring FormatCombinedReport() const;
};

// Inspect an individual path for Windows filesystem & naming bugs
PathValidationResult InspectPathForWindowsBugs(const std::wstring& path, bool isDirectory);

// Inspect entire application environment: executable binary, app directory, and download directory
AppEnvironmentHealth ValidateAppEnvironment(const std::wstring& downloadFolder);

} // namespace Utils
