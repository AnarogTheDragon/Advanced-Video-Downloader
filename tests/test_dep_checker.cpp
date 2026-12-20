#define UNICODE
#define _UNICODE

#undef NDEBUG
#include <windows.h>
#include <iostream>
#include <cassert>
#include "dep_checker.h"
#include "utils.h"
#include "../res/resource.h"

int main() {
    std::wcout << L"Starting AVD Dependency Checker Tests..." << std::endl;

    std::wstring appDir = L"E:\\AVD";

    DepChecker checker;
    checker.Init(NULL, 0, appDir);

    // Synchronously check local dependencies
    auto avd = checker.GetAvd();
    auto ytdlp = checker.GetYtDlp();
    auto deno = checker.GetDeno();
    auto ffmpeg = checker.GetFFmpeg();

    std::wcout << L"[INFO] Initial states:" << std::endl;
    std::wcout << L"  AVD: " << avd.badgeText << std::endl;
    std::wcout << L"  yt-dlp: " << ytdlp.badgeText << std::endl;
    std::wcout << L"  Deno: " << deno.badgeText << std::endl;
    std::wcout << L"  FFmpeg: " << ffmpeg.badgeText << std::endl;

    // Test offline default check (zero network calls, safe against MITM)
    checker.StartCheckAsync(false);
    Sleep(200);

    avd = checker.GetAvd();
    ytdlp = checker.GetYtDlp();
    deno = checker.GetDeno();
    ffmpeg = checker.GetFFmpeg();

    assert(avd.localVersion == AVD_VERSION_WSTR);
    assert(avd.badgeText == (L"AVD: v" AVD_VERSION_WSTR));
    assert(avd.latestVersion.empty()); // No online check was performed!
    assert(!ytdlp.localVersion.empty());
    assert(ytdlp.latestVersion.empty()); // No online check was performed!
    assert(!deno.localVersion.empty());
    assert(deno.latestVersion.empty()); // No online check was performed!
    assert(!ffmpeg.localVersion.empty());
    std::wcout << L"[PASS] StartCheckAsync(false) verified: strictly local inspection, 0 network requests." << std::endl;

    // Run explicit online check
    checker.StartCheckAsync(true);
    Sleep(2500);

    avd = checker.GetAvd();
    ytdlp = checker.GetYtDlp();
    deno = checker.GetDeno();
    ffmpeg = checker.GetFFmpeg();

    std::wcout << L"[INFO] Post-online-check states:" << std::endl;
    std::wcout << L"  AVD:    state=" << (int)avd.state << L" badge=" << avd.badgeText << L" latest=" << avd.latestVersion << std::endl;
    std::wcout << L"  yt-dlp: state=" << (int)ytdlp.state << L" badge=" << ytdlp.badgeText << L" latest=" << ytdlp.latestVersion << std::endl;
    std::wcout << L"  Deno:   state=" << (int)deno.state << L" badge=" << deno.badgeText << L" latest=" << deno.latestVersion << std::endl;
    std::wcout << L"  FFmpeg: state=" << (int)ffmpeg.state << L" badge=" << ffmpeg.badgeText << L" latest=" << ffmpeg.latestVersion << std::endl;

    // In this workspace, yt-dlp.exe and deno.exe exist in E:\AVD, and ffmpeg.exe exists in system PATH
    assert(avd.state != DepState::Missing);
    assert(!ytdlp.localVersion.empty());
    assert(ytdlp.state != DepState::Missing);
    assert(!deno.localVersion.empty());
    assert(deno.state != DepState::Missing);
    assert(!ffmpeg.localVersion.empty());
    assert(ffmpeg.state != DepState::Missing);

    // Test 1: Program folder resolution
    auto resYtDlp = Utils::ResolveComponent(L"E:\\AVD", L"yt-dlp.exe");
    assert(resYtDlp.found);
    assert(resYtDlp.inProgramFolder);
    assert(Utils::PathsEqual(resYtDlp.path, L"E:\\AVD\\yt-dlp.exe"));
    std::wcout << L"[PASS] Priority 1: Component in program folder found and used: " << resYtDlp.path << std::endl;

    // Test 2: System PATH fallback resolution (ffmpeg is in C:\ffmpeg\bin\ffmpeg.exe, not in E:\AVD)
    auto resFFmpeg = Utils::ResolveComponent(L"E:\\AVD", L"ffmpeg.exe");
    assert(resFFmpeg.found);
    assert(!resFFmpeg.inProgramFolder);
    assert(resFFmpeg.inSystemPath);
    assert(!resFFmpeg.path.empty());
    std::wcout << L"[PASS] Priority 2: Component not in folder, found in system PATH and used: " << resFFmpeg.path << std::endl;

    // Test 3: Priority rule when component exists in BOTH program folder and system PATH
    // Create a temporary mock directory with a local ffmpeg.exe
    std::wstring mockDir = L"E:\\AVD\\build\\test_mock_app";
    CreateDirectoryW(L"E:\\AVD\\build", NULL);
    CreateDirectoryW(mockDir.c_str(), NULL);
    std::wstring mockLocalFFmpeg = mockDir + L"\\ffmpeg.exe";
    HANDLE hMock = CreateFileW(mockLocalFFmpeg.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hMock != INVALID_HANDLE_VALUE) {
        CloseHandle(hMock);
    }
    assert(Utils::FileExists(mockLocalFFmpeg));

    auto resBoth = Utils::ResolveComponent(mockDir, L"ffmpeg.exe");
    assert(resBoth.found);
    assert(resBoth.inProgramFolder);
    assert(resBoth.inSystemPath);
    assert(resBoth.hasBoth);
    // MUST use local program folder version and ignore system PATH version!
    assert(Utils::PathsEqual(resBoth.path, mockLocalFFmpeg));
    std::wcout << L"[PASS] Priority 3: Component in BOTH folder and PATH -> uses program folder and ignores PATH: " << resBoth.path << std::endl;

    DeleteFileW(mockLocalFFmpeg.c_str());
    RemoveDirectoryW(mockDir.c_str());

    // Test 4: Missing in both
    auto resMissing = Utils::ResolveComponent(L"E:\\AVD", L"nonexistent_xyz_tool.exe");
    assert(!resMissing.found);
    assert(resMissing.path.empty());
    assert(!resMissing.inProgramFolder);
    assert(!resMissing.inSystemPath);
    std::wcout << L"[PASS] Priority 4: Component in neither folder nor PATH correctly marked missing." << std::endl;

    // Test 5: Subfolder discovery and parentDir tracking
    std::wstring mockRoot = L"E:\\AVD\\build\\test_subfolder_env";
    std::wstring mockSub = mockRoot + L"\\bin";
    CreateDirectoryW(mockRoot.c_str(), NULL);
    CreateDirectoryW(mockSub.c_str(), NULL);
    std::wstring mockSubFFmpeg = mockSub + L"\\ffmpeg.exe";
    HANDLE hSub = CreateFileW(mockSubFFmpeg.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hSub != INVALID_HANDLE_VALUE) CloseHandle(hSub);

    auto resSub = Utils::ResolveComponent(mockRoot, L"ffmpeg.exe");
    assert(resSub.found);
    assert(resSub.inProgramFolder);
    assert(resSub.isSubfolder);
    assert(Utils::PathsEqual(resSub.path, mockSubFFmpeg));
    assert(Utils::PathsEqual(resSub.parentDir, mockSub));
    std::wcout << L"[PASS] Priority 5: Component placed in subfolder detected and parentDir correctly set: " << resSub.path << std::endl;

    // Test 6: Multiple copies deterministic resolution (Root vs Subfolder)
    std::wstring mockRootFFmpeg = mockRoot + L"\\ffmpeg.exe";
    HANDLE hRoot = CreateFileW(mockRootFFmpeg.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hRoot != INVALID_HANDLE_VALUE) CloseHandle(hRoot);

    auto resMulti = Utils::ResolveComponent(mockRoot, L"ffmpeg.exe");
    assert(resMulti.found);
    assert(resMulti.inProgramFolder);
    assert(!resMulti.isSubfolder); // Root level wins over subfolder!
    assert(resMulti.candidateCount == 2);
    assert(Utils::PathsEqual(resMulti.path, mockRootFFmpeg));
    assert(Utils::PathsEqual(resMulti.parentDir, mockRoot));
    std::wcout << L"[PASS] Priority 6: Multiple copies detected (count=" << resMulti.candidateCount << L"), root level chosen deterministically: " << resMulti.path << std::endl;

    DeleteFileW(mockRootFFmpeg.c_str());
    DeleteFileW(mockSubFFmpeg.c_str());
    RemoveDirectoryW(mockSub.c_str());
    RemoveDirectoryW(mockRoot.c_str());

    // Test 7: HTTP Status Code and Error Understanding (HTTP 404 check)
    auto res404 = DepChecker::FetchGitHubLatestRelease(L"yt-dlp/nonexistent-test-repo-xyz12345");
    assert(!res404.success);
    assert(res404.httpStatusCode == 404);
    assert(res404.errorMessage.find(L"404") != std::wstring::npos);
    std::wcout << L"[PASS] Priority 7: HTTP 404 error correctly identified and reported: " << res404.errorMessage << std::endl;

    // Test 8: Non-blocking subprocess timeout defense and deadlock prevention
    int timeoutExitCode = 0;
    DWORD startTick = GetTickCount();
    // Run cmd.exe /c "ping -n 10 127.0.0.1 >nul" with a 600ms timeout
    std::wstring outTimeout = DepChecker::RunProcessGetOutput(L"C:\\Windows\\System32\\cmd.exe", L"/c ping -n 10 127.0.0.1 >nul", 600, false, &timeoutExitCode);
    DWORD elapsed = GetTickCount() - startTick;
    assert(elapsed < 2500); // Must terminate without hanging for 10 seconds!
    assert(outTimeout.find(L"[Error: Process timed out") != std::wstring::npos);
    assert(timeoutExitCode == -1);
    std::wcout << L"[PASS] Priority 8: Non-blocking timeout defense successfully terminated hung child process in " << elapsed << L"ms." << std::endl;

    // Test 9: Per-Component Activity and Update Logs
    assert(!ytdlp.logOutput.empty());
    assert(ytdlp.logOutput.find(L"[") != std::wstring::npos);
    assert(ytdlp.logOutput.find(L"Local binary found:") != std::wstring::npos);
    assert(!deno.logOutput.empty());
    assert(!ffmpeg.logOutput.empty());
    std::wcout << L"[PASS] Priority 9: Per-component troubleshooting logs populated with timestamps and milestones." << std::endl;

    // Test 10: Targeted single-component & AVD asynchronous check
    DWORD singleStart = GetTickCount();
    checker.StartCheckSingleAsync(IDC_BTN_DEP_YTDLP, NULL);
    checker.StartCheckSingleAsync(IDC_BTN_DEP_AVD, NULL);
    Sleep(1500);
    DWORD singleElapsed = GetTickCount() - singleStart;
    auto ytdlpSingle = checker.GetYtDlp();
    auto avdSingle = checker.GetAvd();
    assert(!ytdlpSingle.logOutput.empty());
    assert(!avdSingle.logOutput.empty());
    assert(avdSingle.logOutput.find(L"Current application binary:") != std::wstring::npos);
    assert(avdSingle.logOutput.find(L"Starting online release check for AVD...") != std::wstring::npos);
    std::wcout << L"[PASS] Priority 10: Targeted single-component and AVD checks executed cleanly in " << singleElapsed << L"ms." << std::endl;

    // Test 11: Memory leak and log overfill defense under heavy clicking/long usage
    DepItem stressItem;
    // Simulate 300 identical check requests (e.g. repeated "Up to date" or "HTTP 403 Rate limit")
    for (int i = 0; i < 300; ++i) {
        stressItem.AppendLog(L"Status updated: Up to date (9.0.2)");
    }
    // With deduplication, 300 identical messages MUST NOT produce 300 lines of spam
    assert(stressItem.logOutput.find(L"(repeated 300 times)") != std::wstring::npos);
    assert(stressItem.logOutput.size() < 1000); // Tiny footprint!
    std::wcout << L"[PASS] Priority 11a: Consecutive duplicate log deduplication verified (300 duplicates compressed)." << std::endl;

    // Simulate 1000 distinct messages to test strict rolling buffer capping and memory bounds
    for (int i = 0; i < 1000; ++i) {
        stressItem.AppendLog(L"Distinct event entry " + std::to_wstring(i) + L": process completed successfully with exit code 0.");
    }
    // Must be strictly capped under 12288 characters
    assert(stressItem.logOutput.size() <= 12288);
    assert(stressItem.logOutput.find(L"[... older log entries archived to conserve memory ...]") != std::wstring::npos);
    // Must end with a valid clean newline
    assert(stressItem.logOutput.back() == L'\n');
    std::wcout << L"[PASS] Priority 11b: Log buffer capping strictly bounds memory to <= 12KB with 1000+ entries." << std::endl;

    std::wcout << L"[PASS] All 3 dependencies detected and versions extracted successfully!" << std::endl;
    return 0;
}
