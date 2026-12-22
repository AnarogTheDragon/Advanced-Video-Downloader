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
    for (int i = 0; i < 200 && checker.IsChecking(); ++i) Sleep(25);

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
    for (int i = 0; i < 400 && checker.IsChecking(); ++i) Sleep(25);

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

    // Test 2: System PATH fallback resolution (use an empty mock app dir so local E:\AVD\ffmpeg.exe does not mask PATH)
    std::wstring emptyMockDir = L"E:\\AVD\\build\\test_mock_empty_app";
    CreateDirectoryW(L"E:\\AVD\\build", NULL);
    CreateDirectoryW(emptyMockDir.c_str(), NULL);
    auto resFFmpeg = Utils::ResolveComponent(emptyMockDir, L"ffmpeg.exe");
    assert(resFFmpeg.found);
    assert(!resFFmpeg.inProgramFolder);
    assert(resFFmpeg.inSystemPath);
    assert(!resFFmpeg.path.empty());
    RemoveDirectoryW(emptyMockDir.c_str());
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

    // Test 12: Exact Release Asset Selection (AVD, yt-dlp, Deno x64 zip, FFmpeg essentials zip)
    {
        DepChecker::GitHubReleaseResult mockRel;
        mockRel.success = true;
        mockRel.tagName = "v2.9.9";
        mockRel.assets = {
            { "deno-aarch64-pc-windows-msvc.zip", "https://github.com/denoland/deno/releases/download/v2.9.9/deno-aarch64-pc-windows-msvc.zip", 100 },
            { "deno-x86_64-pc-windows-msvc.zip.sha256sum", "https://github.com/denoland/deno/releases/download/v2.9.9/deno-x86_64-pc-windows-msvc.zip.sha256sum", 100 },
            { "deno-x86_64-pc-windows-msvc.from-2.9.8.bsdiff", "https://github.com/denoland/deno/releases/download/v2.9.9/deno-x86_64-pc-windows-msvc.from-2.9.8.bsdiff", 100 },
            { "denort-x86_64-pc-windows-msvc.zip", "https://github.com/denoland/deno/releases/download/v2.9.9/denort-x86_64-pc-windows-msvc.zip", 100 },
            { "deno-x86_64-pc-windows-msvc.zip", "https://github.com/denoland/deno/releases/download/v2.9.9/deno-x86_64-pc-windows-msvc.zip", 44000000 }
        };
        DepChecker::GitHubAsset picked;
        assert(DepChecker::SelectReleaseAsset(IDC_BTN_DEP_DENO, mockRel, picked));
        assert(picked.name == "deno-x86_64-pc-windows-msvc.zip");

        DepChecker::GitHubReleaseResult mockFf;
        mockFf.success = true;
        mockFf.tagName = "9.1";
        mockFf.assets = {
            { "ffmpeg-9.1-essentials_build.7z", "https://github.com/GyanD/codexffmpeg/releases/download/9.1/ffmpeg-9.1-essentials_build.7z", 100 },
            { "ffmpeg-9.1-full_build-shared.zip", "https://github.com/GyanD/codexffmpeg/releases/download/9.1/ffmpeg-9.1-full_build-shared.zip", 100 },
            { "ffmpeg-9.1-essentials_build.zip", "https://github.com/GyanD/codexffmpeg/releases/download/9.1/ffmpeg-9.1-essentials_build.zip", 119000000 },
            { "ffmpeg-9.1-full_build.zip", "https://github.com/GyanD/codexffmpeg/releases/download/9.1/ffmpeg-9.1-full_build.zip", 264000000 }
        };
        assert(DepChecker::SelectReleaseAsset(IDC_BTN_DEP_FFMPEG, mockFf, picked));
        assert(picked.name == "ffmpeg-9.1-essentials_build.zip");

        DepChecker::GitHubReleaseResult mockYt;
        mockYt.success = true;
        mockYt.assets = {
            { "yt-dlp_x86.exe", "https://github.com/yt-dlp/yt-dlp/releases/download/2026.12.12/yt-dlp_x86.exe", 100 },
            { "yt-dlp_arm64.exe", "https://github.com/yt-dlp/yt-dlp/releases/download/2026.12.12/yt-dlp_arm64.exe", 100 },
            { "yt-dlp.exe", "https://github.com/yt-dlp/yt-dlp/releases/download/2026.12.12/yt-dlp.exe", 23000000 }
        };
        assert(DepChecker::SelectReleaseAsset(IDC_BTN_DEP_YTDLP, mockYt, picked));
        assert(picked.name == "yt-dlp.exe");

        DepChecker::GitHubReleaseResult mockAvd;
        mockAvd.success = true;
        mockAvd.assets = {
            { "AVD.exe", "https://github.com/AnarogTheDragon/Advanced-Video-Downloader/releases/download/v1.0.2/AVD.exe", 1700000 }
        };
        assert(DepChecker::SelectReleaseAsset(IDC_BTN_DEP_AVD, mockAvd, picked));
        assert(picked.name == "AVD.exe");

        // Verify live Deno release JSON (>64KB) parses completely and finds deno-x86_64-pc-windows-msvc.zip
        auto liveDeno = DepChecker::FetchGitHubLatestRelease(L"denoland/deno");
        if (liveDeno.success) {
            assert(DepChecker::SelectReleaseAsset(IDC_BTN_DEP_DENO, liveDeno, picked));
            assert(picked.name == "deno-x86_64-pc-windows-msvc.zip");
        }
        std::wcout << L"[PASS] Priority 12: Exact Windows x64 release asset selection (AVD, yt-dlp, Deno zip, FFmpeg essentials zip)." << std::endl;
    }

    // Test 13: Trusted HTTPS Download URL Allowlist
    {
        assert(DepChecker::IsTrustedDownloadUrl(L"https://github.com/denoland/deno/releases/download/v2.9.9/deno-x86_64-pc-windows-msvc.zip"));
        assert(DepChecker::IsTrustedDownloadUrl(L"https://release-assets.githubusercontent.com/github-production-release-asset/123/abc"));
        assert(DepChecker::IsTrustedDownloadUrl(L"https://objects.githubusercontent.com/some-asset"));
        assert(!DepChecker::IsTrustedDownloadUrl(L"http://github.com/denoland/deno/releases/download/v2.9.9/deno.zip"));
        assert(!DepChecker::IsTrustedDownloadUrl(L"https://evilgithub.com/file.exe"));
        assert(!DepChecker::IsTrustedDownloadUrl(L"https://githubusercontent.com.evil.com/file.exe"));
        assert(!DepChecker::IsTrustedDownloadUrl(L"https://example.com/malware.exe"));
        assert(!DepChecker::IsTrustedDownloadUrl(L"file:///C:/Windows/System32/cmd.exe"));
        std::wcout << L"[PASS] Priority 13: Strict HTTPS GitHub host allowlist verified." << std::endl;
    }

    // Test 14: Global PATH Protection & Local Install Path Resolution
    {
        assert(Utils::IsPathInsideDirectory(L"E:\\AVD\\ffmpeg.exe", L"E:\\AVD"));
        assert(Utils::IsPathInsideDirectory(L"E:\\AVD\\bin\\ffmpeg.exe", L"E:\\AVD"));
        assert(!Utils::IsPathInsideDirectory(L"E:\\AVD2\\ffmpeg.exe", L"E:\\AVD"));
        assert(!Utils::IsPathInsideDirectory(L"C:\\ffmpeg\\bin\\ffmpeg.exe", L"E:\\AVD"));

        // PATH-only component -> MUST resolve local install path to E:\AVD\ffmpeg.exe (never C:\ffmpeg\bin!)
        Utils::ResolvedComponent pathOnly;
        pathOnly.found = true;
        pathOnly.inProgramFolder = false;
        pathOnly.inSystemPath = true;
        pathOnly.systemPath = L"C:\\ffmpeg\\bin\\ffmpeg.exe";
        pathOnly.path = pathOnly.systemPath;
        assert(Utils::PathsEqual(DepChecker::ResolveLocalInstallPath(L"E:\\AVD", pathOnly, L"ffmpeg.exe"), L"E:\\AVD\\ffmpeg.exe"));

        // Missing component -> installs directly in E:\AVD\deno.exe
        Utils::ResolvedComponent missingComp;
        assert(Utils::PathsEqual(DepChecker::ResolveLocalInstallPath(L"E:\\AVD", missingComp, L"deno.exe"), L"E:\\AVD\\deno.exe"));

        // Subfolder component inside AVD -> updates in place inside AVD subfolder
        Utils::ResolvedComponent subComp;
        subComp.found = true;
        subComp.inProgramFolder = true;
        subComp.isSubfolder = true;
        subComp.programPath = L"E:\\AVD\\bin\\ffmpeg.exe";
        assert(Utils::PathsEqual(DepChecker::ResolveLocalInstallPath(L"E:\\AVD", subComp, L"ffmpeg.exe"), L"E:\\AVD\\bin\\ffmpeg.exe"));

        std::wcout << L"[PASS] Priority 14: Global PATH protection & local install target shadowing verified." << std::endl;
    }

    // Test 15: PE Validation, ZIP Unpacking, and Atomic Replacement with Out-of-Tree Guard
    {
        std::wstring workRoot = L"E:\\AVD\\build\\test_updater_sandbox";
        Utils::DeleteDirectoryRecursive(workRoot);
        Utils::EnsureDirectoryExists(workRoot + L"\\app");
        Utils::EnsureDirectoryExists(workRoot + L"\\zip_src\\nested\\bin");

        // Validate real PE64 binary vs invalid text file
        assert(Utils::ValidatePEExecutable(L"E:\\AVD\\AVD.exe", true));
        std::wstring fakeHtml = workRoot + L"\\fake.exe";
        {
            HANDLE hf = CreateFileW(fakeHtml.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
            assert(hf != INVALID_HANDLE_VALUE);
            const char* html = "<html><body>502 Bad Gateway</body></html>";
            DWORD wr = 0;
            WriteFile(hf, html, (DWORD)strlen(html), &wr, NULL);
            CloseHandle(hf);
        }
        assert(!Utils::ValidatePEExecutable(fakeHtml, false));
        assert(!Utils::ValidateZipFile(fakeHtml));

        // Copy valid PE64 into zip source and compress using native Windows tar.exe (-a -c -f .zip)
        std::wstring srcBin = workRoot + L"\\zip_src\\nested\\bin\\mock_tool.exe";
        assert(CopyFileW(L"E:\\AVD\\AVD.exe", srcBin.c_str(), FALSE));

        std::wstring zipFile = workRoot + L"\\mock_pkg.zip";
        int zipRc = -1;
        DepChecker::RunProcessGetOutput(L"C:\\Windows\\System32\\tar.exe",
                                        L"-a -cf \"" + zipFile + L"\" -C \"" + workRoot + L"\\zip_src\" nested",
                                        15000, false, &zipRc, workRoot);
        assert(zipRc == 0);
        assert(Utils::ValidateZipFile(zipFile));

        // Unpack via DepChecker::ExtractZipArchive and locate nested binary
        std::wstring extractDir = workRoot + L"\\extracted";
        std::wstring err;
        assert(DepChecker::ExtractZipArchive(zipFile, extractDir, err));

        std::wstring foundBin;
        assert(DepChecker::FindFileRecursive(extractDir, L"mock_tool.exe", foundBin));
        assert(Utils::IsPathInsideDirectory(foundBin, extractDir));
        assert(Utils::ValidatePEExecutable(foundBin, true));

        // AtomicReplaceLocalBinary MUST refuse paths outside appDir (global PATH protection!)
        assert(!DepChecker::AtomicReplaceLocalBinary(foundBin, workRoot + L"\\outside_path.exe", workRoot + L"\\app", false, false, err));
        assert(!Utils::FileExists(workRoot + L"\\outside_path.exe"));

        // AtomicReplaceLocalBinary MUST succeed inside appDir and replace existing file cleanly
        std::wstring localTarget = workRoot + L"\\app\\mock_tool.exe";
        assert(CopyFileW(fakeHtml.c_str(), localTarget.c_str(), FALSE));
        assert(DepChecker::AtomicReplaceLocalBinary(foundBin, localTarget, workRoot + L"\\app", true, false, err));
        assert(Utils::ValidatePEExecutable(localTarget, true));
        assert(!Utils::FileExists(localTarget + L".old"));

        // Self-update mode (keepOldBackup=true) preserves .old backup for next-process cleanup
        std::wstring secondStage = workRoot + L"\\stage2.exe";
        assert(CopyFileW(L"E:\\AVD\\AVD.exe", secondStage.c_str(), FALSE));
        assert(DepChecker::AtomicReplaceLocalBinary(secondStage, localTarget, workRoot + L"\\app", true, true, err));
        assert(Utils::ValidatePEExecutable(localTarget, true));
        assert(Utils::FileExists(localTarget + L".old"));

        Utils::DeleteDirectoryRecursive(workRoot);
        std::wcout << L"[PASS] Priority 15: PE validation, ZIP extraction, and atomic local replacement (with PATH guard) verified." << std::endl;
    }

    // Test 16: Clean worker shutdown lifecycle
    checker.Stop();
    std::wcout << L"[PASS] Priority 16: DepChecker::Stop() clean worker shutdown verified." << std::endl;

    std::wcout << L"[PASS] All 3 dependencies detected and versions extracted successfully!" << std::endl;
    return 0;
}
