#undef NDEBUG
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <cassert>
#include <iostream>
#include <fstream>
#include <thread>
#include <vector>
#include <windows.h>
#include "../src/utils.h"
#include "../src/queue_manager.h"
#include "../src/config.h"
#include "../src/external_ipc.h"

int main() {
    std::wcout << L"Starting AVD Smart History, Config & Duplicate Tests...\n";

    // 1. Test IsSameUrl
    assert(Utils::IsSameUrl(L"https://youtube.com/watch?v=123", L"https://youtube.com/watch?v=123/"));
    assert(Utils::IsSameUrl(L"HTTPS://YOUTUBE.COM/watch?v=abc", L"https://youtube.com/watch?v=abc"));
    assert(!Utils::IsSameUrl(L"https://youtube.com/watch?v=123", L"https://youtube.com/watch?v=456"));
    std::wcout << L"[PASS] IsSameUrl comparisons\n";

    // 2. Test Autonaming rules
    assert(Utils::PrepareInitialAutoname(L"") == L"video1");
    assert(Utils::PrepareInitialAutoname(L"   ") == L"video1");
    assert(Utils::IncrementAutoname(L"") == L"video1");
    assert(Utils::IncrementAutoname(L"video1") == L"video2");
    assert(Utils::IncrementAutoname(L"video2") == L"video3");
    assert(Utils::SanitizeFilename(L"") == L"video1");
    assert(Utils::SanitizeFilename(L"   ") == L"video1");
    assert(Utils::SanitizeFilename(L"...") == L"video1");

    assert(Utils::PrepareInitialAutoname(L"64") == L"64");
    assert(Utils::IncrementAutoname(L"64") == L"65");
    assert(Utils::IncrementAutoname(L"65") == L"66");

    assert(Utils::PrepareInitialAutoname(L"Guide video") == L"Guide video 1");
    assert(Utils::IncrementAutoname(L"Guide video 1") == L"Guide video 2");
    assert(Utils::IncrementAutoname(L"Guide video 2") == L"Guide video 3");

    assert(Utils::PrepareInitialAutoname(L"Guide video33") == L"Guide video33");
    assert(Utils::IncrementAutoname(L"Guide video33") == L"Guide video34");

    assert(Utils::PrepareInitialAutoname(L"Guide video 33") == L"Guide video 33");
    assert(Utils::IncrementAutoname(L"Guide video 33") == L"Guide video 34");

    assert(Utils::PrepareInitialAutoname(L"Guide video-33") == L"Guide video-33");
    assert(Utils::IncrementAutoname(L"Guide video-33") == L"Guide video-34");

    // Negative numbers: ignores negative
    assert(Utils::PrepareInitialAutoname(L"-5") == L"5");
    assert(Utils::IncrementAutoname(L"5") == L"6");

    // Zero
    assert(Utils::PrepareInitialAutoname(L"0") == L"0");
    assert(Utils::IncrementAutoname(L"0") == L"1");

    // Sanitization
    assert(Utils::SanitizeFilename(L"Invalid:<>*?\"|Name") == L"Invalid_'_Name");
    assert(Utils::SanitizeFilename(L"Post by @hyploom.bsky.social - Bluesky") == L"Post by @hyploom.bsky.social - Bluesky");
    assert(Utils::SanitizeFilename(L"Clip (2026) - \"Best\" 'Take' _v1.2_") == L"Clip (2026) - 'Best' 'Take' _v1.2_");
    std::wcout << L"[PASS] Smart Autonaming logic\n";

    // 3. Test PathsEqual and Case-Insensitive Path Normalization
    assert(Utils::PathsEqual(L"E:\\AVD\\Downloads", L"e:\\avd\\downloads"));
    assert(Utils::PathsEqual(L"E:\\AVD\\Downloads", L"E:\\AVD\\DOWNLOADS"));
    assert(Utils::PathsEqual(L"E:\\AVD\\Downloads\\", L"E:/AVD/downloads"));
    assert(Utils::PathsEqual(L"\"E:\\AVD\\Downloads\"", L"e:\\avd\\downloads\\"));
    assert(!Utils::PathsEqual(L"E:\\AVD\\Downloads", L"E:\\AVD\\OtherFolder"));
    std::wcout << L"[PASS] PathsEqual & Case-Insensitive folder matching\n";

    // 4. Test .txt File Reading & URL Extraction
    std::wstring txtPath = L"E:\\AVD\\tests\\sample_links.txt";
    {
        std::ofstream txtOut(txtPath.c_str());
        txtOut << "First video: https://youtube.com/watch?v=aaa111\n";
        txtOut << "https://video.twimg.com/amplify_video/sample.m3u8\n";
        txtOut << "Some note with https://youtu.be/bbb222 and other text\n";
        txtOut.close();
    }
    assert(Utils::FileExists(txtPath));
    std::wstring readContent = Utils::ReadTextFile(txtPath);
    assert(!readContent.empty());
    std::vector<std::wstring> extracted = Utils::ExtractAllUrls(readContent);
    assert(extracted.size() == 3);
    assert(extracted[0] == L"https://youtube.com/watch?v=aaa111");
    assert(extracted[1] == L"https://video.twimg.com/amplify_video/sample.m3u8");
    assert(extracted[2] == L"https://youtu.be/bbb222");
    DeleteFileW(txtPath.c_str());
    std::wcout << L"[PASS] .txt File Reading & URL Extraction\n";

    // 5. Test Config Recovery from Broken/Impossible Values
    ConfigManager cm;
    // Overwrite config.ini with impossible/corrupted values
    std::wstring cfgPath = cm.GetConfigPath();
    WritePrivateProfileStringW(L"Settings", L"Format", L"-999", cfgPath.c_str());
    WritePrivateProfileStringW(L"Settings", L"MaxConcurrent", L"99999", cfgPath.c_str());
    WritePrivateProfileStringW(L"Settings", L"DownloadFolder", L"???***InvalidFolder", cfgPath.c_str());
    WritePrivateProfileStringW(L"Settings", L"AutonameValue", L"::::***???", cfgPath.c_str());

    cm.LoadConfig();
    assert(cm.GetConfig().format == 0); // Reset to Auto
    assert(cm.GetConfig().maxConcurrent == 1); // Default & reset to 1 (Sequential) for anti-bot safety
    assert(cm.GetConfig().useDefaultFolder == true); // Reset to default folder
    assert(cm.GetConfig().autoCheckUpdates == false); // Disabled by default for security / anti-MITM
    assert(Utils::PathsEqual(cm.GetConfig().downloadFolder, cm.GetDefaultDownloadFolder()));
    assert(!cm.GetConfig().autonameValue.empty());
    assert(cm.GetConfig().autonameValue == L"video1");
    std::wcout << L"[PASS] Config recovery from broken/impossible values\n";

    // 6. Test In-Memory Persistence When config.ini is Deleted
    DeleteFileW(cfgPath.c_str());
    assert(!Utils::FileExists(cfgPath));
    // Settings remain alive in memory:
    assert(cm.GetConfig().format == 0);
    assert(cm.GetConfig().maxConcurrent == 1);
    assert(cm.GetConfig().autoCheckUpdates == false);
    // Saving recreates it properly:
    cm.GetConfig().autonameValue = L"video1";
    cm.SaveConfig();
    assert(Utils::FileExists(cfgPath));
    std::wcout << L"[PASS] In-Memory Persistence when config.ini is deleted\n";

    // 7. Test QueueManager Duplicate Detection & Missing File Tracking
    QueueManager qm;
    std::wstring appDir = L"E:\\AVD";
    qm.Init(NULL, appDir);

    // Initial state: empty
    assert(!qm.IsUrlActiveOrQueued(L"https://example.com/video1"));

    // Add item 1
    int id1 = qm.AddItem(L"https://example.com/video1", L"64", 0, appDir + L"\\Downloads");
    assert(id1 > 0);
    assert(qm.IsUrlActiveOrQueued(L"https://example.com/video1"));

    // Simulate item in progress: duplicate check must return true
    assert(qm.IsUrlActiveOrQueued(L"https://example.com/video1/")); // with slash
    std::wcout << L"[PASS] IsUrlActiveOrQueued duplicate detection\n";

    // Create a dummy file on disk for completed download test
    std::wstring testFilePath = appDir + L"\\Downloads\\test_video_123.mp4";
    std::ofstream ofs(testFilePath.c_str());
    ofs << "dummy video content";
    ofs.close();
    assert(Utils::FileExists(testFilePath));

    // Test LoadInitialHistory with existing file
    std::vector<HistoryItem> hist;
    HistoryItem h1;
    h1.url = L"https://example.com/existing";
    h1.filename = L"test_video_123.mp4";
    h1.fullPath = testFilePath;
    h1.format = L"MP4";
    h1.date = L"2026-10-22";
    h1.sizeStr = L"1 MB";
    hist.push_back(h1);

    // Also add a missing file entry in history
    HistoryItem h2;
    h2.url = L"https://example.com/missing";
    h2.filename = L"missing_video.mp4";
    h2.fullPath = appDir + L"\\Downloads\\non_existent_file.mp4";
    h2.format = L"MP4";
    h2.date = L"2026-10-22";
    h2.sizeStr = L"5 MB";
    hist.push_back(h2);

    QueueManager qm2;
    qm2.Init(NULL, appDir);
    qm2.LoadInitialHistory(hist);

    auto itemExisting = qm2.FindExistingItemByUrl(L"https://example.com/existing");
    assert(itemExisting != nullptr);
    assert(itemExisting->status == ItemStatus::Completed);
    assert(itemExisting->statusText == L"Completed");

    auto itemMissing = qm2.FindExistingItemByUrl(L"https://example.com/missing");
    assert(itemMissing != nullptr);
    assert(itemMissing->status == ItemStatus::Failed);
    assert(itemMissing->statusText == L"Missing");
    std::wcout << L"[PASS] LoadInitialHistory detects existing file as Completed and missing file as Missing\n";

    // Test ValidateExistingFiles: delete testFilePath and validate
    DeleteFileW(testFilePath.c_str());
    assert(!Utils::FileExists(testFilePath));

    qm2.ValidateExistingFiles();
    assert(itemExisting->status == ItemStatus::Failed);
    assert(itemExisting->statusText == L"Missing");
    std::wcout << L"[PASS] ValidateExistingFiles marks removed file as Missing\n";

    // 8. Test Utils::CheckPrerequisites enforces yt-dlp, deno, and ffmpeg
    std::wstring missing;
    bool prereqs = Utils::CheckPrerequisites(L"E:\\AVD", missing);
    assert(prereqs == true);
    assert(missing.empty());

    wchar_t origPath[32768] = { 0 };
    GetEnvironmentVariableW(L"PATH", origPath, 32768);
    SetEnvironmentVariableW(L"PATH", L"");
    std::wstring missingAll;
    bool prereqsFail = Utils::CheckPrerequisites(L"E:\\AVD\\build\\non_existent_dir", missingAll);
    SetEnvironmentVariableW(L"PATH", origPath);
    assert(prereqsFail == false);
    assert(missingAll.find(L"yt-dlp.exe") != std::wstring::npos);
    assert(missingAll.find(L"deno.exe") != std::wstring::npos);
    assert(missingAll.find(L"ffmpeg.exe") != std::wstring::npos);
    std::wcout << L"[PASS] Utils::CheckPrerequisites enforces yt-dlp.exe, deno.exe, and ffmpeg.exe\n";

    // 9. Test Windows Path and Naming Bug Inspector
    {
        // 9a. Normal clean path
        auto rClean = Utils::InspectPathForWindowsBugs(L"E:\\AVD\\Downloads", true);
        assert(!rClean.HasErrors());
        assert(!rClean.HasWarnings());

        // 9b. Trailing space in segment
        auto rTrailSpace = Utils::InspectPathForWindowsBugs(L"C:\\BadFolder \\AVD.exe", false);
        assert(rTrailSpace.HasErrors());
        bool foundTrailSpace = false;
        for (const auto& iss : rTrailSpace.issues) {
            if (iss.ruleName == L"Trailing Space") foundTrailSpace = true;
        }
        assert(foundTrailSpace);

        // 9c. Trailing period in segment
        auto rTrailDot = Utils::InspectPathForWindowsBugs(L"C:\\BadFolder.\\Downloads", true);
        assert(rTrailDot.HasErrors());
        bool foundTrailDot = false;
        for (const auto& iss : rTrailDot.issues) {
            if (iss.ruleName == L"Trailing Period") foundTrailDot = true;
        }
        assert(foundTrailDot);

        // 9d. DOS Reserved device names (CON, AUX, NUL, COM1, LPT1)
        auto rCon = Utils::InspectPathForWindowsBugs(L"C:\\con\\Downloads", true);
        assert(rCon.HasErrors());

        auto rAux = Utils::InspectPathForWindowsBugs(L"C:\\Tools\\aux.txt", false);
        assert(rAux.HasErrors());

        auto rNul = Utils::InspectPathForWindowsBugs(L"C:\\NUL\\file.mp4", false);
        assert(rNul.HasErrors());

        auto rCom1 = Utils::InspectPathForWindowsBugs(L"C:\\Folder\\com1.bin", false);
        assert(rCom1.HasErrors());

        // But "Contact" or "Auxiliary" should NOT trigger false positive
        auto rContact = Utils::InspectPathForWindowsBugs(L"C:\\Contact\\test.exe", false);
        assert(!rContact.HasErrors());

        // 9e. MAX_PATH (> 240 chars for directory)
        std::wstring longDir = L"C:\\";
        while (longDir.length() < 245) {
            longDir += L"VeryLongDirectoryName\\";
        }
        auto rLong = Utils::InspectPathForWindowsBugs(longDir, true);
        assert(rLong.HasErrors());

        // 9f. Non-ASCII characters (e.g. Cyrillic/CJK) and common symbols/folders are valid without nag warnings
        auto rCyrillic = Utils::InspectPathForWindowsBugs(L"C:\\Users\\Иван\\Downloads", true);
        assert(!rCyrillic.HasErrors() && !rCyrillic.HasWarnings());

        // 9g. Common characters (%, &, (), -, _, ', spaces) in folder paths are allowed safely
        auto rPercent = Utils::InspectPathForWindowsBugs(L"C:\\Downloads\\%20Folder (2026) - 'Clips' & _Temp_", true);
        assert(!rPercent.HasErrors() && !rPercent.HasWarnings());

        // 9h. Illegal Win32 characters (< > | ? *)
        auto rIllegal = Utils::InspectPathForWindowsBugs(L"C:\\Downloads\\Bad?Folder", true);
        assert(rIllegal.HasErrors());

        // 9i. Executable name malformations
        auto rExeDoubleDot = Utils::InspectPathForWindowsBugs(L"C:\\AVD\\AVD..exe", false);
        assert(rExeDoubleDot.HasErrors());

        auto rExeSpace = Utils::InspectPathForWindowsBugs(L"C:\\AVD\\AVD .exe", false);
        assert(rExeSpace.HasErrors());

        auto rExeBadExt = Utils::InspectPathForWindowsBugs(L"C:\\AVD\\AVD.bat", false);
        assert(rExeBadExt.HasErrors());

        std::wcout << L"[PASS] Windows Path and Naming Bug Inspector (MAX_PATH, DOS reserved, trailing dots/spaces, encoding)\n";
    }

    // 10. Test BuildChildEnvironmentBlock (strictly read-only, custom child environment)
    {
        wchar_t hostPathBefore[32768] = { 0 };
        GetEnvironmentVariableW(L"PATH", hostPathBefore, 32768);

        std::vector<wchar_t> envBlock = Utils::BuildChildEnvironmentBlock(L"C:\\CustomTools\\bin", L"C:\\Temp\\deno");
        assert(!envBlock.empty());
        assert(envBlock.size() >= 2);
        // Ends with double null
        assert(envBlock[envBlock.size() - 1] == L'\0');
        assert(envBlock[envBlock.size() - 2] == L'\0');

        // Verify host process PATH is 100% UNTOUCHED
        wchar_t hostPathAfter[32768] = { 0 };
        GetEnvironmentVariableW(L"PATH", hostPathAfter, 32768);
        assert(wcscmp(hostPathBefore, hostPathAfter) == 0);

        // Parse block and verify PATH starts with prepended path and DENO_DIR is present
        bool foundPrependInPath = false;
        bool foundDeno = false;
        const wchar_t* p = envBlock.data();
        while (*p != L'\0') {
            std::wstring e = p;
            p += e.length() + 1;
            if (e.rfind(L"PATH=C:\\CustomTools\\bin;", 0) == 0) {
                foundPrependInPath = true;
            }
            if (e == L"DENO_DIR=C:\\Temp\\deno") {
                foundDeno = true;
            }
        }
        assert(foundPrependInPath);
        assert(foundDeno);
        std::wcout << L"[PASS] BuildChildEnvironmentBlock (read-only host PATH, isolated child environment)\n";
    }

    // 11. Test QueueManager Cancel, Retry, Delete operations without deadlocks or crashes
    {
        QueueManager qm;
        qm.Init(NULL, appDir);
        qm.SetPaused(true); // Keep items in Queued state so Retry doesn't spawn external yt-dlp processes

        // Add 2 items
        int id1 = qm.AddItem(L"https://example.com/video1", L"video1", 0, appDir + L"\\Downloads");
        int id2 = qm.AddItem(L"https://example.com/video2", L"video2", 0, appDir + L"\\Downloads");
        assert(id1 > 0 && id2 > 0);

        auto itm1 = qm.GetItemById(id1);
        auto itm2 = qm.GetItemById(id2);
        assert(itm1 != nullptr && itm2 != nullptr);
        assert(itm1->status == ItemStatus::Queued);
        assert(itm2->status == ItemStatus::Queued);

        // Cancel Queued item (previously caused recursive mutex self-deadlock / crash)
        qm.CancelItem(id1);
        assert(itm1->status == ItemStatus::Cancelled);
        assert(itm1->statusText == L"Canceled");

        // Verify Canceled item stays in list and can be retried cleanly
        assert(qm.RetryItem(id1) == true);
        assert(itm1->status == ItemStatus::Queued);
        assert(itm1->statusText == L"Queued");
        qm.CancelItem(id1);
        assert(itm1->status == ItemStatus::Cancelled);
        assert(itm1->statusText == L"Canceled");

        // Set item 2 to Failed, then Retry (previously caused recursive mutex self-deadlock / crash)
        itm2->status = ItemStatus::Failed;
        itm2->statusText = L"Failed";
        assert(qm.RetryItem(id2) == true);
        assert(itm2->status == ItemStatus::Queued);
        assert(itm2->statusText == L"Queued");

        // Delete item 1 (Cancelled item, without disk file)
        assert(qm.DeleteItem(id1, false) == true);
        assert(qm.GetItemById(id1) == nullptr);

        // Delete item 2 (Queued item)
        assert(qm.DeleteItem(id2, false) == true);
        assert(qm.GetItemById(id2) == nullptr);

        std::wcout << L"[PASS] QueueManager Cancel, Retry, Delete operations (zero deadlocks)\n";
    }

    // 12. Test Relaxed Windows-Safe Character Sanitization & Pre-Download Name Synchronization
    {
        // Preserves common symbols (spaces, _, ., ', -, (), [], &, %, etc.), normalizes '"' -> '\'', replaces OS-illegal < > : / \ | ? * with '_'
        assert(Utils::SanitizeFilename(L"My Video 1.mp4") == L"My Video 1.mp4");
        assert(Utils::SanitizeFilename(L"Video: Part 1 [HD] (2026)") == L"Video_ Part 1 [HD] (2026)");
        assert(Utils::SanitizeFilename(L"Special!@#$%^&*()_+Symbols") == L"Special!@#$%^&_()_+Symbols");
        assert(Utils::SanitizeFilename(L"Spaces   and   Tabs\t\r\n") == L"Spaces and Tabs");
        assert(Utils::SanitizeFilename(L"__test..name__") == L"__test..name__");
        assert(Utils::SanitizeFilename(L"CON") == L"_CON");
        assert(Utils::SanitizeFilename(L"CON.mp4") == L"_CON.mp4");
        assert(Utils::SanitizeFilename(L"???") == L"video1");

        // Verify pre-download name synchronization in QueueManager::AddItem
        QueueManager qm;
        qm.Init(NULL, appDir);
        int itemId = qm.AddItem(L"https://example.com/test", L"Episode 1: Pilot [1080p] - \"Intro\"", 0, appDir + L"\\Downloads");
        assert(itemId > 0);

        auto itm = qm.GetItemById(itemId);
        assert(itm != nullptr);
        // Before download starts, customFilename, displayTitle, and finalFilename are already synchronized!
        assert(itm->customFilename == L"Episode 1_ Pilot [1080p] - 'Intro'");
        assert(itm->displayTitle == L"Episode 1_ Pilot [1080p] - 'Intro'");
        assert(itm->finalFilename == L"Episode 1_ Pilot [1080p] - 'Intro'");

        std::wcout << L"[PASS] Relaxed Windows-Safe Character Sanitization & Pre-Download Name Sync\n";
    }

    // 13. Test Extension Extraction, URL Title Extraction, and QueueManager::RenameItem
    {
        // A. Utils::GetFileExtension, EnsureFileExtension, StripFileExtension tests
        assert(Utils::GetFileExtension(L"htez6.mp4") == L".mp4");
        assert(Utils::GetFileExtension(L"C:\\Downloads\\video.mkv") == L".mkv");
        assert(Utils::GetFileExtension(L"no_extension") == L"");
        assert(Utils::GetFileExtension(L"C:\\folder.with.dot\\video") == L"");
        assert(Utils::GetFileExtension(L"archive.tar.gz") == L".gz");
        assert(Utils::EnsureFileExtension(L"Post by @hyploom.bsky.social - Bluesky", L".mp4") == L"Post by @hyploom.bsky.social - Bluesky.mp4");
        assert(Utils::EnsureFileExtension(L"Post by @hyploom.bsky.social - Bluesky.mp4", L".mp4") == L"Post by @hyploom.bsky.social - Bluesky.mp4");
        assert(Utils::StripFileExtension(L"Post by @hyploom.bsky.social - Bluesky", L".mp4") == L"Post by @hyploom.bsky.social - Bluesky");
        assert(Utils::StripFileExtension(L"Post by @hyploom.bsky.social - Bluesky.mp4", L".mp4") == L"Post by @hyploom.bsky.social - Bluesky");
        assert(Utils::IsKnownMediaExtension(L".mp4"));
        assert(!Utils::IsKnownMediaExtension(L".social - Bluesky"));

        // B. Utils::ExtractCleanTitleFromUrl tests (direct HLS, CDN tokens, manifest stripping)
        std::wstring rawUrl = L"https://voidfralom.org/1d99ddd9b8b95b73a813d9c4f9e0a010:2026110908:83210fb1-d303-4ee6-8ad9-ed78ef7b3db9/1/1/2/6/8/4/3/htez6.mp4:hls:manifest.m3u8";
        assert(Utils::ExtractCleanTitleFromUrl(rawUrl) == L"htez6");

        assert(Utils::ExtractCleanTitleFromUrl(L"https://cdn.example.com/videos/stream_720p.m3u8") == L"stream_720p");
        assert(Utils::ExtractCleanTitleFromUrl(L"https://cdn.example.com/shows/season1/manifest.mpd") == L"season1");
        assert(Utils::ExtractCleanTitleFromUrl(L"https://www.youtube.com/watch?v=12345") == L"");

        // C. QueueManager::RenameItem tests
        QueueManager qm;
        qm.Init(NULL, appDir);
        std::wstring testDir = appDir + L"\\Downloads";
        Utils::EnsureDirectoryExists(testDir);

        // Create a dummy completed file on disk
        std::wstring dummyFile = testDir + L"\\test_origin.mp4";
        HANDLE hFile = CreateFileW(dummyFile.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        assert(hFile != INVALID_HANDLE_VALUE);
        CloseHandle(hFile);

        int itemId = qm.AddItem(L"https://example.com/item1", L"test_origin", 1, testDir);
        auto itm = qm.GetItemById(itemId);
        assert(itm != nullptr);
        itm->status = ItemStatus::Completed;
        itm->statusText = L"Completed";
        itm->fullPath = dummyFile;
        itm->finalFilename = L"test_origin.mp4";
        itm->displayTitle = L"test_origin.mp4";

        // Test 1: Rename without typing extension -> appends .mp4 exactly once
        std::wstring err;
        bool ok = qm.RenameItem(itemId, L"renamed_video", &err);
        assert(ok);
        assert(itm->finalFilename == L"renamed_video.mp4");
        assert(itm->displayTitle == L"renamed_video.mp4");
        assert(Utils::FileExists(testDir + L"\\renamed_video.mp4"));
        assert(!Utils::FileExists(dummyFile));

        // Test 2b: Rename with dots and symbols in title -> MUST keep dots AND preserve .mp4!
        ok = qm.RenameItem(itemId, L"Post by @hyploom.bsky.social - Bluesky", &err);
        assert(ok);
        assert(itm->finalFilename == L"Post by @hyploom.bsky.social - Bluesky.mp4");
        assert(itm->displayTitle == L"Post by @hyploom.bsky.social - Bluesky.mp4");
        assert(Utils::FileExists(testDir + L"\\Post by @hyploom.bsky.social - Bluesky.mp4"));

        // Test 2: Rename with typing .mp4 extension -> does NOT produce .mp4.mp4!
        ok = qm.RenameItem(itemId, L"second_name.mp4", &err);
        assert(ok);
        assert(itm->finalFilename == L"second_name.mp4");
        assert(itm->displayTitle == L"second_name.mp4");
        assert(Utils::FileExists(testDir + L"\\second_name.mp4"));
        assert(!Utils::FileExists(testDir + L"\\Post by @hyploom.bsky.social - Bluesky.mp4"));

        // Test 3: Rename to same name -> succeeds immediately
        ok = qm.RenameItem(itemId, L"second_name", &err);
        assert(ok);

        // Test 4: Rename when target already exists on disk -> fails with clear error
        std::wstring blockerFile = testDir + L"\\existing_blocker.mp4";
        HANDLE hBlocker = CreateFileW(blockerFile.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        assert(hBlocker != INVALID_HANDLE_VALUE);
        CloseHandle(hBlocker);

        ok = qm.RenameItem(itemId, L"existing_blocker", &err);
        assert(!ok);
        assert(err.find(L"already exists") != std::wstring::npos);

        // Test 5: Rename when file was removed outside AVD -> marks item as Missing
        DeleteFileW((testDir + L"\\second_name.mp4").c_str());
        ok = qm.RenameItem(itemId, L"another_name", &err);
        assert(!ok);
        assert(itm->status == ItemStatus::Failed);
        assert(itm->statusText == L"Missing");

        // Clean up test files
        DeleteFileW(blockerFile.c_str());

        std::wcout << L"[PASS] GetFileExtension, CleanTitleFromUrl, and QueueManager RenameItem\n";
    }

    // 14. Test QueueManager Pause / Resume controller
    {
        std::wstring testDir = Utils::GetAppDir();
        QueueManager qm;
        qm.Init(NULL, testDir);
        assert(!qm.IsPaused());
        assert(qm.GetActiveCount() == 0);

        qm.SetPaused(true);
        assert(qm.IsPaused());

        int id1 = qm.AddItem(L"https://example.com/pause_test1", L"pause1", 0, testDir);
        int id2 = qm.AddItem(L"https://example.com/pause_test2", L"pause2", 0, testDir);
        auto item1 = qm.GetItemById(id1);
        auto item2 = qm.GetItemById(id2);
        assert(item1->status == ItemStatus::Queued);
        assert(item2->status == ItemStatus::Queued);

        // ProcessQueue while paused must NOT dispatch any items
        qm.ProcessQueue();
        assert(item1->status == ItemStatus::Queued);
        assert(item2->status == ItemStatus::Queued);
        assert(qm.GetActiveCount() == 0);

        // Unpause: updates pause state
        qm.SetPaused(false);
        assert(!qm.IsPaused());

        std::wcout << L"[PASS] QueueManager Pause/Resume controller and ActiveCount queries\n";
    }

    // 15. Test ConfigManager QueuePaused persistence
    {
        ConfigManager cm;
        cm.GetConfig().queuePaused = true;
        cm.SaveConfig();

        ConfigManager cmReload;
        cmReload.LoadConfig();
        assert(cmReload.GetConfig().queuePaused == true);

        cmReload.GetConfig().queuePaused = false;
        cmReload.SaveConfig();

        ConfigManager cmReload2;
        cmReload2.LoadConfig();
        assert(cmReload2.GetConfig().queuePaused == false);

        std::wcout << L"[PASS] ConfigManager QueuePaused INI serialization and recovery\n";
    }

    // 16. Test Bluesky & generic stream URL title extraction + case-sensitive URL equality
    {
        std::wstring bsky1 = L"https://video.bsky.app/watch/did%3Aplc%3Adjknmgmameo3sugflywbv4wx/bafkreif3cif4cgszi2wsjwtmvvjxwhjuxlypec3rijhj4tlxiarvdzehym/720p/video.m3u8?session_id=dcjshpc3v7jc739hutrg";
        std::wstring bsky2 = L"https://video.bsky.app/watch/did%3Aplc%3A3jmyqbquspsba6redhurc3b7/bafkreidoujqa4clzsq34v27gvkgp7mpghgpz66cm5rol6rntrbi2z3rbaq/720p/video.m3u8?session_id=dciorp6919hc73d7s1ag";

        std::wstring title1 = Utils::ExtractCleanTitleFromUrl(bsky1);
        std::wstring title2 = Utils::ExtractCleanTitleFromUrl(bsky2);
        assert(title1 == L"bafkreif3cif4cgszi2wsjwtmvvjxwhjuxlypec3rijhj4tlxiarvdzehym");
        assert(title2 == L"bafkreidoujqa4clzsq34v27gvkgp7mpghgpz66cm5rol6rntrbi2z3rbaq");
        assert(title1 != title2);
        assert(title1 != L"video" && title1 != L"720p");

        // Generic stream URLs with no unique path segments must NOT return "video", "720p", hostname, or scheme
        assert(Utils::ExtractCleanTitleFromUrl(L"https://cdn.example.com/720p/video.m3u8") == L"");
        assert(Utils::ExtractCleanTitleFromUrl(L"https://cdn.example.com/video.mp4") == L"");
        assert(Utils::ExtractCleanTitleFromUrl(L"https://cdn.example.com/1080p/master.m3u8") == L"");

        // Path case sensitivity preserved while authority (scheme + host) remains case-insensitive
        assert(Utils::IsSameUrl(L"https://youtu.be/AbCdEf", L"HTTPS://YOUTU.BE/AbCdEf"));
        assert(!Utils::IsSameUrl(L"https://youtu.be/AbCdEf", L"https://youtu.be/abcdef"));

        std::wcout << L"[PASS] Bluesky/generic stream title extraction & RFC URL equality\n";
    }

    // 17. Test MoveFileWithoutOverwrite collision protection & concurrent move thread-safety
    {
        QueueManager qm;
        qm.Init(NULL, appDir);

        std::wstring stageDir = appDir + L"\\tests\\stage_collision";
        std::wstring saveDir = appDir + L"\\tests\\save_collision";
        Utils::EnsureDirectoryExists(stageDir);
        Utils::EnsureDirectoryExists(saveDir);

        auto writePayload = [](const std::wstring& path, const std::string& content) {
            std::ofstream f(path.c_str(), std::ios::binary | std::ios::trunc);
            f << content;
            f.close();
        };
        auto readPayload = [](const std::wstring& path) -> std::string {
            std::ifstream f(path.c_str(), std::ios::binary);
            std::string s((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
            return s;
        };

        // Clean any leftover files in saveDir first
        for (const auto& name : { L"video.mp4", L"video (1).mp4", L"video (2).mp4",
                                  L"concurrent.mp4", L"concurrent (1).mp4", L"concurrent (2).mp4", L"concurrent (3).mp4",
                                  L"_CON.mp4", L"dir_block (1).mp4" }) {
            DeleteFileW((saveDir + L"\\" + name).c_str());
        }
        RemoveDirectoryW((saveDir + L"\\dir_block.mp4").c_str());

        // Pre-existing file MUST never be overwritten
        writePayload(saveDir + L"\\video.mp4", "ORIGINAL_VIDEO_1");

        std::wstring src2 = stageDir + L"\\video.mp4";
        writePayload(src2, "SECOND_VIDEO_2");
        std::wstring outPath2, outName2;
        assert(qm.MoveFileWithoutOverwrite(src2, saveDir, L"video.mp4", 1, outPath2, outName2));
        assert(outName2 == L"video (1).mp4");
        assert(readPayload(saveDir + L"\\video.mp4") == "ORIGINAL_VIDEO_1");
        assert(readPayload(outPath2) == "SECOND_VIDEO_2");
        assert(!Utils::FileExists(src2));

        // Third collision -> video (2).mp4
        std::wstring src3 = stageDir + L"\\video.mp4";
        writePayload(src3, "THIRD_VIDEO_3");
        std::wstring outPath3, outName3;
        assert(qm.MoveFileWithoutOverwrite(src3, saveDir, L"video.mp4", 2, outPath3, outName3));
        assert(outName3 == L"video (2).mp4");
        assert(readPayload(outPath3) == "THIRD_VIDEO_3");

        // Directory with colliding name must not be overwritten or cause failure
        CreateDirectoryW((saveDir + L"\\dir_block.mp4").c_str(), NULL);
        std::wstring srcDirBlock = stageDir + L"\\dir_block.mp4";
        writePayload(srcDirBlock, "DIR_BLOCK_DATA");
        std::wstring outPathDir, outNameDir;
        assert(qm.MoveFileWithoutOverwrite(srcDirBlock, saveDir, L"dir_block.mp4", 3, outPathDir, outNameDir));
        assert(outNameDir == L"dir_block (1).mp4");
        assert(readPayload(outPathDir) == "DIR_BLOCK_DATA");

        // Dotted preferred filename without explicit extension MUST preserve source .mp4 extension
        std::wstring srcDot1 = stageDir + L"\\media_00001.mp4";
        writePayload(srcDot1, "DOT_VIDEO_1");
        std::wstring outDotPath1, outDotName1;
        assert(qm.MoveFileWithoutOverwrite(srcDot1, saveDir, L"Post by @hyploom.bsky.social - Bluesky", 5, outDotPath1, outDotName1));
        assert(outDotName1 == L"Post by @hyploom.bsky.social - Bluesky.mp4");
        assert(Utils::FileExists(saveDir + L"\\Post by @hyploom.bsky.social - Bluesky.mp4"));

        std::wstring srcDot2 = stageDir + L"\\media_00002.mp4";
        writePayload(srcDot2, "DOT_VIDEO_2");
        std::wstring outDotPath2, outDotName2;
        assert(qm.MoveFileWithoutOverwrite(srcDot2, saveDir, L"Post by @hyploom.bsky.social - Bluesky", 6, outDotPath2, outDotName2));
        assert(outDotName2 == L"Post by @hyploom.bsky.social - Bluesky (1).mp4");
        assert(readPayload(outDotPath1) == "DOT_VIDEO_1");
        assert(readPayload(outDotPath2) == "DOT_VIDEO_2");

        // Reserved DOS name protection
        std::wstring srcCon = stageDir + L"\\staging_con.mp4";
        writePayload(srcCon, "DOS_SAFE");
        std::wstring outPathCon, outNameCon;
        assert(qm.MoveFileWithoutOverwrite(srcCon, saveDir, L"CON.mp4", 4, outPathCon, outNameCon));
        assert(outNameCon == L"_CON.mp4");

        // Concurrent collision test (4 parallel workers saving "concurrent.mp4" simultaneously)
        std::vector<std::thread> workers;
        std::vector<std::wstring> outNames(4);
        std::vector<bool> okFlags(4, false);
        for (int t = 0; t < 4; ++t) {
            std::wstring sPath = stageDir + L"\\c_" + std::to_wstring(t) + L".mp4";
            writePayload(sPath, "WORKER_" + std::to_string(t));
            workers.emplace_back([&, t, sPath]() {
                std::wstring op;
                okFlags[t] = qm.MoveFileWithoutOverwrite(sPath, saveDir, L"concurrent.mp4", 10 + t, op, outNames[t]);
            });
        }
        for (auto& w : workers) w.join();

        for (int t = 0; t < 4; ++t) {
            assert(okFlags[t]);
        }
        assert(Utils::FileExists(saveDir + L"\\concurrent.mp4"));
        assert(Utils::FileExists(saveDir + L"\\concurrent (1).mp4"));
        assert(Utils::FileExists(saveDir + L"\\concurrent (2).mp4"));
        assert(Utils::FileExists(saveDir + L"\\concurrent (3).mp4"));

        // Cleanup temporary test directories
        for (const auto& name : { L"video.mp4", L"video (1).mp4", L"video (2).mp4",
                                  L"concurrent.mp4", L"concurrent (1).mp4", L"concurrent (2).mp4", L"concurrent (3).mp4",
                                  L"Post by @hyploom.bsky.social - Bluesky.mp4",
                                  L"Post by @hyploom.bsky.social - Bluesky (1).mp4",
                                  L"_CON.mp4", L"dir_block (1).mp4" }) {
            DeleteFileW((saveDir + L"\\" + name).c_str());
        }
        RemoveDirectoryW((saveDir + L"\\dir_block.mp4").c_str());
        RemoveDirectoryW(saveDir.c_str());
        RemoveDirectoryW(stageDir.c_str());

        std::wcout << L"[PASS] Collision-free file saving & concurrent non-overwrite guarantees\n";
    }

    // 18. Test ExternalIPC parsers (avd://, CLI, JSON) and live loopback ExternalHttpServer
    {
        // A. avd:// URI parsing
        ExternalDownloadRequest uriReq;
        assert(ExternalIPC::ParseAvdUri(
            L"avd://download?url=https%3A%2F%2Fvideo.bsky.app%2Fwatch%2Fcid%2F720p%2Fvideo.m3u8%3Fsession%3D1&title=My%20Clip&format=mp4&referer=https%3A%2F%2Fbsky.app%2F",
            uriReq));
        assert(uriReq.url == L"https://video.bsky.app/watch/cid/720p/video.m3u8?session=1");
        assert(uriReq.title == L"My Clip");
        assert(uriReq.formatCode == 1);
        assert(uriReq.referer == L"https://bsky.app/");

        // Browser-normalized trailing slash after host/action
        ExternalDownloadRequest slashReq;
        assert(ExternalIPC::ParseAvdUri(L"avd://download/?url=https%3A%2F%2Fexample.com%2Fv.m3u8&format=mp3", slashReq));
        assert(slashReq.url == L"https://example.com/v.m3u8");
        assert(slashReq.formatCode == 2);

        // Reject unsafe non-http(s) schemes
        ExternalDownloadRequest badReq;
        assert(!ExternalIPC::ParseAvdUri(L"avd://download?url=javascript:alert(1)", badReq));
        assert(!ExternalIPC::ParseAvdUri(L"avd://download?url=file:///C:/Windows/win.ini", badReq));

        // B. CLI arg parsing (including ignoring --cleanup-old-exe <pid> self-update flag)
        std::vector<ExternalDownloadRequest> cliReqs;
        bool unreg = false;
        assert(!ExternalIPC::ParseExternalArgs({ L"--cleanup-old-exe", L"12345" }, cliReqs, unreg));
        assert(cliReqs.empty() && !unreg);
        assert(ExternalIPC::ParseExternalArgs(
            { L"--cleanup-old-exe", L"9999", L"--url", L"https://youtube.com/watch?v=dQw4w9WgXcQ", L"--title", L"Demo", L"--format", L"auto", L"--referer", L"https://youtube.com/" },
            cliReqs, unreg));
        assert(!unreg);
        assert(cliReqs.size() == 1);
        assert(cliReqs[0].url == L"https://youtube.com/watch?v=dQw4w9WgXcQ");
        assert(cliReqs[0].title == L"Demo");
        assert(cliReqs[0].formatCode == 0);

        // C. JSON batch + round-trip serialization
        std::string serialized = ExternalIPC::SerializeRequestsJson(cliReqs);
        std::vector<ExternalDownloadRequest> parsedJson;
        assert(ExternalIPC::ParseDownloadJson(serialized, parsedJson));
        assert(parsedJson.size() == 1);
        assert(parsedJson[0].url == L"https://youtube.com/watch?v=dQw4w9WgXcQ");
        assert(parsedJson[0].title == L"Demo");

        // C2. Origin allowlist validation (Chrome 32-char [a-p], Firefox random UUIDs, reject web/null/malformed)
        assert(!ExternalIPC::IsAllowedHttpOrigin(""));
        assert(ExternalIPC::IsAllowedHttpOrigin("chrome-extension://abcdefghijklmnopabcdefghijklmnop"));
        assert(ExternalIPC::IsAllowedHttpOrigin("CHROME-EXTENSION://PONMLKJIHGFEDCBAabcdefghijklmnop"));
        assert(ExternalIPC::IsAllowedHttpOrigin("moz-extension://12345678-9abc-4def-8123-456789abcdef"));
        assert(ExternalIPC::IsAllowedHttpOrigin("MOZ-EXTENSION://A1B2C3D4-E5F6-4789-ABCD-0123456789EF"));
        assert(!ExternalIPC::IsAllowedHttpOrigin("chrome-extension://abcdefghijklmnop")); // too short (16)
        assert(!ExternalIPC::IsAllowedHttpOrigin("chrome-extension://abcdefghijklmnopabcdefghijklmnoq")); // invalid 'q'
        assert(!ExternalIPC::IsAllowedHttpOrigin("chrome-extension://abcdefghijklmnopabcdefghijklmnop/")); // trailing slash
        assert(!ExternalIPC::IsAllowedHttpOrigin("moz-extension://12345678-9abc-4def-8123-456789abcdeg")); // non-hex 'g'
        assert(!ExternalIPC::IsAllowedHttpOrigin("moz-extension://not-a-valid-uuid"));
        assert(!ExternalIPC::IsAllowedHttpOrigin("moz-extension://12345678-9abc-4def-8123-456789abcdef/"));
        assert(!ExternalIPC::IsAllowedHttpOrigin("http://example.com"));
        assert(!ExternalIPC::IsAllowedHttpOrigin("https://evil.example"));
        assert(!ExternalIPC::IsAllowedHttpOrigin("http://127.0.0.1:8080"));
        assert(!ExternalIPC::IsAllowedHttpOrigin("http://localhost:3000"));
        assert(!ExternalIPC::IsAllowedHttpOrigin("null"));
        assert(!ExternalIPC::IsAllowedHttpOrigin("extension://abcdefghijklmnopabcdefghijklmnop"));

        // D. Live loopback HTTP server round-trip & security origin check
        QueueManager qm;
        qm.Init(NULL, appDir);
        qm.SetPaused(true);

        struct HttpTestCtx {
            ExternalHttpServer* pSrv = nullptr;
            QueueManager* pQm = nullptr;
            std::wstring saveDir;
        };

        const wchar_t TEST_WND_CLS[] = L"AVD_HttpTestSink";
        WNDCLASSEXW wc = { sizeof(WNDCLASSEXW) };
        wc.lpfnWndProc = [](HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) -> LRESULT {
            if (msg == WM_AVD_EXTERNAL_ADD) {
                HttpTestCtx* ctx = (HttpTestCtx*)GetWindowLongPtrW(hWnd, GWLP_USERDATA);
                if (ctx && ctx->pSrv && ctx->pQm) {
                    auto task = ctx->pSrv->TakePendingTask((uint64_t)wParam);
                    if (task) {
                        int added = 0;
                        for (const auto& r : task->requests) {
                            ctx->pQm->AddItem(r.url, r.title, r.formatCode < 0 ? 0 : r.formatCode, ctx->saveDir, r.referer);
                            added++;
                        }
                        {
                            std::lock_guard<std::mutex> lock(task->mutex);
                            task->result.queuedCount = added;
                            task->result.paused = ctx->pQm->IsPaused();
                            task->completed = true;
                        }
                        task->cv.notify_one();
                    }
                }
                return 0;
            }
            return DefWindowProcW(hWnd, msg, wParam, lParam);
        };
        wc.hInstance = GetModuleHandleW(NULL);
        wc.lpszClassName = TEST_WND_CLS;
        RegisterClassExW(&wc);

        HWND hSink = CreateWindowExW(0, TEST_WND_CLS, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, wc.hInstance, NULL);
        assert(hSink != NULL);

        ExternalHttpServer srv;
        HttpTestCtx ctx{ &srv, &qm, appDir + L"\\Downloads" };
        SetWindowLongPtrW(hSink, GWLP_USERDATA, (LONG_PTR)&ctx);

        const unsigned short testPort = 45899;
        assert(srv.Start(hSink, &qm, testPort));

        // Message pump running briefly on a dedicated test check
        std::atomic<bool> pumpStop{false};
        std::thread clientThread([&]() {
            auto sendRawHttp = [&](const std::string& raw) -> std::string {
                SOCKET c = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
                assert(c != INVALID_SOCKET);
                sockaddr_in sa = { 0 };
                sa.sin_family = AF_INET;
                sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
                sa.sin_port = htons(testPort);
                assert(connect(c, (sockaddr*)&sa, sizeof(sa)) == 0);
                send(c, raw.data(), (int)raw.size(), 0);
                std::string resp;
                char rbuf[4096];
                int n = 0;
                while ((n = recv(c, rbuf, sizeof(rbuf), 0)) > 0) {
                    resp.append(rbuf, n);
                }
                closesocket(c);
                return resp;
            };

            // 1) /ping check
            std::string pingResp = sendRawHttp("GET /ping HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n");
            assert(pingResp.find("200 OK") != std::string::npos);
            assert(pingResp.find("\"app\":\"AVD\"") != std::string::npos);
            assert(pingResp.find("\"cookiesSupported\":true") != std::string::npos);

            // 2) External untrusted web / null / malformed Origins must receive 403 "Untrusted origin" without wildcard CORS
            for (const std::string& badOrig : { std::string("https://evil.example"),
                                                std::string("http://evil.example"),
                                                std::string("http://127.0.0.1:8080"),
                                                std::string("null"),
                                                std::string("chrome-extension://abcdefghijklmnop"),
                                                std::string("moz-extension://not-a-uuid") }) {
                std::string evilResp = sendRawHttp("POST /download HTTP/1.1\r\nHost: 127.0.0.1\r\nOrigin: " + badOrig + "\r\nContent-Type: application/json\r\nContent-Length: 31\r\n\r\n{\"url\":\"https://example.com/x\"}");
                assert(evilResp.find("403 Forbidden") != std::string::npos);
                assert(evilResp.find("\"Untrusted origin\"") != std::string::npos);
                assert(evilResp.find("Access-Control-Allow-Origin") == std::string::npos);

                std::string evilOpt = sendRawHttp("OPTIONS /ping HTTP/1.1\r\nHost: 127.0.0.1\r\nOrigin: " + badOrig + "\r\n\r\n");
                assert(evilOpt.find("403 Forbidden") != std::string::npos);
                assert(evilOpt.find("\"Untrusted origin\"") != std::string::npos);
            }

            // 3) OPTIONS preflight for Chrome & Firefox extension origins on /ping and /download
            std::string chromeOrigin = "chrome-extension://abcdefghijklmnopabcdefghijklmnop";
            std::string ffOriginA = "moz-extension://12345678-9abc-4def-8123-456789abcdef";
            std::string ffOriginB = "MOZ-EXTENSION://F0E1D2C3-B4A5-6789-ABCD-EF0123456789";

            std::string optChromePing = sendRawHttp("OPTIONS /ping HTTP/1.1\r\nHost: 127.0.0.1\r\nOrigin: " + chromeOrigin + "\r\nAccess-Control-Request-Method: GET\r\n\r\n");
            assert(optChromePing.find("204 No Content") != std::string::npos);
            assert(optChromePing.find("Access-Control-Allow-Origin: " + chromeOrigin + "\r\n") != std::string::npos);
            assert(optChromePing.find("Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n") != std::string::npos);
            assert(optChromePing.find("Access-Control-Allow-Headers: Content-Type\r\n") != std::string::npos);

            std::string optFfDl = sendRawHttp("OPTIONS /download HTTP/1.1\r\nHost: 127.0.0.1\r\nOrigin: " + ffOriginA + "\r\nAccess-Control-Request-Method: POST\r\nAccess-Control-Request-Headers: content-type\r\n\r\n");
            assert(optFfDl.find("204 No Content") != std::string::npos);
            assert(optFfDl.find("Access-Control-Allow-Origin: " + ffOriginA + "\r\n") != std::string::npos);
            assert(optFfDl.find("Access-Control-Allow-Methods: GET, POST, OPTIONS\r\n") != std::string::npos);
            assert(optFfDl.find("Access-Control-Allow-Headers: Content-Type\r\n") != std::string::npos);

            // 4) GET /ping from Firefox extension origin succeeds and echoes Origin
            std::string ffPing = sendRawHttp("GET /ping HTTP/1.1\r\nHost: 127.0.0.1\r\nOrigin: " + ffOriginA + "\r\nConnection: close\r\n\r\n");
            assert(ffPing.find("200 OK") != std::string::npos);
            assert(ffPing.find("Access-Control-Allow-Origin: " + ffOriginA + "\r\n") != std::string::npos);

            // 5) Chrome extension Origin POST /download succeeds, queues item, and echoes Origin
            std::string body = "{\"url\":\"https://video.bsky.app/watch/did/bafkreitest123/720p/video.m3u8\",\"title\":\"ExtClip\",\"format\":\"mp4\"}";
            std::string extReq = "POST /download HTTP/1.1\r\nHost: 127.0.0.1\r\nOrigin: " + chromeOrigin + "\r\nContent-Type: application/json\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
            std::string okResp = sendRawHttp(extReq);
            assert(okResp.find("200 OK") != std::string::npos);
            assert(okResp.find("\"queued\":1") != std::string::npos);
            assert(okResp.find("Access-Control-Allow-Origin: " + chromeOrigin + "\r\n") != std::string::npos);

            // 6) Firefox extension Origin (distinct random UUID, mixed case) POST /download succeeds and echoes Origin
            std::string ffBody = "{\"url\":\"https://video.bsky.app/watch/did/bafkreiff456/720p/video.m3u8\",\"title\":\"FirefoxClip\",\"format\":\"mp4\"}";
            std::string ffReq = "POST /download HTTP/1.1\r\nHost: 127.0.0.1\r\nOrigin: " + ffOriginB + "\r\nContent-Type: application/json\r\nContent-Length: " + std::to_string(ffBody.size()) + "\r\n\r\n" + ffBody;
            std::string ffResp = sendRawHttp(ffReq);
            assert(ffResp.find("200 OK") != std::string::npos);
            assert(ffResp.find("\"queued\":1") != std::string::npos);
            assert(ffResp.find("Access-Control-Allow-Origin: " + ffOriginB + "\r\n") != std::string::npos);

            pumpStop = true;
            PostMessageW(hSink, WM_NULL, 0, 0);
        });

        MSG m;
        while (!pumpStop.load() && GetMessageW(&m, NULL, 0, 0)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        clientThread.join();
        srv.Stop();
        DestroyWindow(hSink);
        UnregisterClassW(TEST_WND_CLS, wc.hInstance);

        int act = 0, q = 0, cmp = 0;
        qm.GetCounts(act, q, cmp);
        assert(q == 2);

        std::wcout << L"[PASS] ExternalIPC parsers & live loopback HTTP bridge (ping, origin guard, queue)\n";
    }

    // 19. Test QueueManager thread-safe snapshots, formatCode history restore, componentsReady gate, and Shutdown
    {
        QueueManager qm;
        qm.Init(NULL, appDir);

        // Verify LoadInitialHistory restores formatCode accurately for Retry/UI icons
        std::vector<HistoryItem> histItems;
        HistoryItem hMp3;
        hMp3.filename = L"song.mp3";
        hMp3.format = L"MP3";
        hMp3.url = L"https://example.com/song";
        hMp3.fullPath = appDir + L"\\nonexistent_song.mp3";
        histItems.push_back(hMp3);

        HistoryItem hMp4;
        hMp4.filename = L"movie.mp4";
        hMp4.format = L"MP4";
        hMp4.url = L"https://example.com/movie";
        hMp4.fullPath = appDir + L"\\nonexistent_movie.mp4";
        histItems.push_back(hMp4);

        HistoryItem hAud;
        hAud.filename = L"track.flac";
        hAud.format = L"Audio";
        hAud.url = L"https://example.com/track";
        hAud.fullPath = appDir + L"\\nonexistent_track.flac";
        histItems.push_back(hAud);

        qm.LoadInitialHistory(histItems);
        auto snaps = qm.GetAllItemSnapshots();
        assert(snaps.size() == 3);
        assert(snaps[0].formatCode == 2); // MP3
        assert(snaps[1].formatCode == 1); // MP4
        assert(snaps[2].formatCode == 3); // Audio

        // Verify SetComponentsReady(false) holds queued items without dispatching workers
        qm.SetComponentsReady(false);
        assert(!qm.AreComponentsReady());
        int heldId = qm.AddItem(L"https://example.com/held_until_ready", L"held_clip", 1, appDir + L"\\Downloads");
        qm.ProcessQueue();
        QueueItemSnapshot heldSnap;
        assert(qm.GetItemSnapshot(heldId, heldSnap));
        assert(heldSnap.status == ItemStatus::Queued);
        assert(qm.GetActiveCount() == 0);

        // Verify MarkItemMissing and Shutdown
        assert(qm.MarkItemMissing(heldId));
        assert(qm.GetItemSnapshot(heldId, heldSnap));
        assert(heldSnap.status == ItemStatus::Failed);
        assert(heldSnap.statusText == L"Missing");
        qm.Shutdown();

        std::wcout << L"[PASS] QueueManager snapshots, history formatCode restore, componentsReady gate & Shutdown\n";
    }

    // 20. Test Media Metadata Badges (format/resolution/bitrate), yt-dlp Meta Parsing, and History Persistence
    {
        // A. Video & Audio badge formatting
        assert(QueueManager::FormatMediaInfoBadge(L"mp4", 1920, 1080, L"", 128.0, false) == L"MP4 \u2022 1080p");
        assert(QueueManager::FormatMediaInfoBadge(L"webm", 3840, 2160, L"", 160.0, false) == L"WEBM \u2022 2160p");
        assert(QueueManager::FormatMediaInfoBadge(L"mp4", 560, 640, L"", 96.0, false) == L"MP4 \u2022 560x640");
        assert(QueueManager::FormatMediaInfoBadge(L"mp4", 720, 1280, L"", 128.0, false) == L"MP4 \u2022 720x1280");
        assert(QueueManager::FormatMediaInfoBadge(L"mp3", 0, 0, L"audio only", 192.4, true) == L"MP3 \u2022 192 kbps");
        assert(QueueManager::FormatMediaInfoBadge(L"m4a", 0, 0, L"audio only", 127.8, true) == L"M4A \u2022 128 kbps");
        assert(QueueManager::FormatMediaInfoBadge(L"mkv", 0, 0, L"", 0.0, false) == L"MKV");

        // B. ParseYtDlpMetaLine parsing
        std::wstring metaOut;
        bool isAudioOut = false;
        assert(QueueManager::ParseYtDlpMetaLine(L"mp4|1920|1080|1920x1080|128.5|4200|avc1|mp4a", 0, metaOut, isAudioOut));
        assert(metaOut == L"MP4 \u2022 1080p");
        assert(!isAudioOut);

        assert(QueueManager::ParseYtDlpMetaLine(L"mp4|560|640|560x640|96|800|avc1|mp4a", 0, metaOut, isAudioOut));
        assert(metaOut == L"MP4 \u2022 560x640");
        assert(!isAudioOut);

        assert(QueueManager::ParseYtDlpMetaLine(L"opus|NA|NA|audio only|160.2|160.2|none|opus", 0, metaOut, isAudioOut));
        assert(metaOut == L"OPUS \u2022 160 kbps");
        assert(isAudioOut);

        // FormatCode 2 (MP3 preset) forces MP3 container badge on before_dl preview
        assert(QueueManager::ParseYtDlpMetaLine(L"webm|NA|NA|audio only|192|192|none|opus", 2, metaOut, isAudioOut));
        assert(metaOut == L"MP3 \u2022 192 kbps");
        assert(isAudioOut);

        // C. Persist and reload MediaInfo through history.ini + legacy extension fallback
        ConfigManager cm2;

        HistoryItem h1;
        h1.date = L"2026-12-22 12:00:00";
        h1.filename = L"movie.mp4";
        h1.format = L"Auto";
        h1.mediaInfo = L"MP4 \u2022 1080p";
        h1.status = L"Completed";
        h1.url = L"https://example.com/movie_1080p";
        h1.fullPath = appDir + L"\\movie.mp4";
        h1.sizeStr = L"120MiB";

        HistoryItem h2;
        h2.date = L"2026-12-22 12:05:00";
        h2.filename = L"legacy_track.mp3";
        h2.format = L"MP3";
        h2.mediaInfo = L""; // legacy history record without MediaInfo
        h2.status = L"Completed";
        h2.url = L"https://example.com/legacy_track";
        h2.fullPath = appDir + L"\\legacy_track.mp3";
        h2.sizeStr = L"4.2MiB";

        cm2.SaveAllHistory({ h1, h2 });
        auto loaded = cm2.LoadHistory();
        assert(loaded.size() == 2);
        assert(loaded[0].mediaInfo == L"MP4 \u2022 1080p");
        assert(loaded[1].mediaInfo.empty());
        cm2.ClearHistory();

        QueueManager qm2;
        qm2.Init(NULL, appDir);
        qm2.LoadInitialHistory(loaded);
        auto snaps = qm2.GetAllItemSnapshots();
        assert(snaps.size() == 2);
        assert(snaps[0].mediaInfo == L"MP4 \u2022 1080p");
        assert(!snaps[0].isAudioOnly);
        assert(snaps[1].mediaInfo == L"MP3");
        assert(snaps[1].isAudioOnly);

        std::wcout << L"[PASS] Media Metadata Badges, yt-dlp Meta Parsing & History Persistence\n";
    }

    // 21. Test Multi-Video Staging Prefix, Numbered Naming, Auto-Split Cards, Independent Delete & PartLabel Persistence
    {
        // A. StripStagingAutonumberPrefix
        assert(QueueManager::StripStagingAutonumberPrefix(L"avd00001_My Video.mp4") == L"My Video.mp4");
        assert(QueueManager::StripStagingAutonumberPrefix(L"avd00012_Post #2.mp4") == L"Post #2.mp4");
        assert(QueueManager::StripStagingAutonumberPrefix(L"12345_RealNumberedTitle.mp4") == L"12345_RealNumberedTitle.mp4");
        assert(QueueManager::StripStagingAutonumberPrefix(L"avd00001_") == L"avd00001_");

        // B. BuildMultiFilePreferredNames
        {
            auto single = QueueManager::BuildMultiFilePreferredNames({ L"media_00001.mp4" }, L"Dance", 0);
            assert(single.size() == 1 && single[0] == L"Dance.mp4");

            auto twoSameCustom = QueueManager::BuildMultiFilePreferredNames(
                { L"media_00001.mp4", L"media_00002.mp4" }, L"Moroi on X_ 'Dance'", 0);
            assert(twoSameCustom.size() == 2);
            assert(twoSameCustom[0] == L"Moroi on X_ 'Dance' (1).mp4");
            assert(twoSameCustom[1] == L"Moroi on X_ 'Dance' (2).mp4");

            auto threeSameYtDlp = QueueManager::BuildMultiFilePreferredNames(
                { L"avd00001_SameClip.mp4", L"avd00002_SameClip.mp4", L"avd00003_SameClip.mp4" }, L"", 0);
            assert(threeSameYtDlp.size() == 3);
            assert(threeSameYtDlp[0] == L"SameClip (1).mp4");
            assert(threeSameYtDlp[1] == L"SameClip (2).mp4");
            assert(threeSameYtDlp[2] == L"SameClip (3).mp4");

            auto twoDistinctPlaylist = QueueManager::BuildMultiFilePreferredNames(
                { L"avd00001_Intro #1.mp4", L"avd00002_Outro #2.mp4" }, L"", 0);
            assert(twoDistinctPlaylist.size() == 2);
            assert(twoDistinctPlaylist[0] == L"Intro #1.mp4");
            assert(twoDistinctPlaylist[1] == L"Outro #2.mp4");

            // yt-dlp Twitter/X identical-base " #1", " #2" suffixes normalize cleanly to " (1)", " (2)"
            auto twoTwitterHash = QueueManager::BuildMultiFilePreferredNames(
                { L"avd00001_Moroi - Dance... #1.mp4", L"avd00002_Moroi - Dance... #2.mp4" }, L"", 0);
            assert(twoTwitterHash.size() == 2);
            assert(twoTwitterHash[0] == L"Moroi - Dance (1).mp4");
            assert(twoTwitterHash[1] == L"Moroi - Dance (2).mp4");
        }

        // C. End-to-end FinalizeJobFiles card splitting, ordering, exact sizes, and independent delete
        std::wstring mvRoot = appDir + L"\\build\\test_multivideo";
        std::wstring mvStage = mvRoot + L"\\stage";
        std::wstring mvSave = mvRoot + L"\\save";
        Utils::EnsureDirectoryExists(mvStage);
        Utils::EnsureDirectoryExists(mvSave);

        auto writeBytes = [](const std::wstring& path, size_t count, char fill) {
            std::ofstream ofs(path.c_str(), std::ios::binary | std::ios::trunc);
            std::string buf(count, fill);
            ofs.write(buf.data(), (std::streamsize)buf.size());
        };

        std::wstring f1 = mvStage + L"\\media_00001.mp4";
        std::wstring f2 = mvStage + L"\\media_00002.mp4";
        writeBytes(f1, 4096, 'A');
        writeBytes(f2, 8192, 'B');

        QueueManager qmMv;
        qmMv.Init(NULL, appDir);
        qmMv.SetPaused(true);

        int idBefore = qmMv.AddItem(L"https://example.com/before", L"BeforeClip", 0, mvSave);
        int idMulti = qmMv.AddItem(L"https://x.com/Moroi_Dergy/status/2134515706074919087", L"Dance Post", 0, mvSave);
        int idAfter = qmMv.AddItem(L"https://example.com/after", L"AfterClip", 0, mvSave);

        int extraCreated = 0;
        DWORD sysErr = 0;
        assert(qmMv.FinalizeJobFiles(idMulti, { f1, f2 }, L"Dance Post", mvSave, appDir, &extraCreated, &sysErr));
        assert(extraCreated == 1);

        auto snaps = qmMv.GetAllItemSnapshots();
        assert(snaps.size() == 4);
        // Exact order: Before -> Dance Post (1) -> Dance Post (2) -> After
        assert(snaps[0].id == idBefore);
        assert(snaps[1].id == idMulti);
        assert(snaps[1].finalFilename == L"Dance Post (1).mp4");
        assert(snaps[1].displayTitle == L"Dance Post (1).mp4");
        assert(snaps[1].partLabel.empty()); // Part badge is strictly for active download progress, never shown after completion
        assert(snaps[1].sizeStr == L"4.00 KB");
        assert(snaps[1].status == ItemStatus::Completed);

        assert(snaps[2].id != idMulti && snaps[2].id != idBefore && snaps[2].id != idAfter);
        assert(snaps[2].finalFilename == L"Dance Post (2).mp4");
        assert(snaps[2].displayTitle == L"Dance Post (2).mp4");
        assert(snaps[2].partLabel.empty());
        assert(snaps[2].sizeStr == L"8.00 KB");
        assert(snaps[2].status == ItemStatus::Completed);
        assert(snaps[2].url == snaps[1].url);

        assert(snaps[3].id == idAfter);

        // Verify independent Delete on Video 2 leaves Video 1 untouched on disk and in list
        assert(qmMv.DeleteItem(snaps[2].id, true));
        assert(!Utils::FileExists(mvSave + L"\\Dance Post (2).mp4"));
        assert(Utils::FileExists(mvSave + L"\\Dance Post (1).mp4"));
        assert(qmMv.GetItemById(snaps[1].id) != nullptr);

        // Verify collision increment for already-numbered preferred name "Dance Post (1).mp4" -> "Dance Post (2).mp4" (not "(1) (1)")
        std::wstring f3 = mvStage + L"\\media_00003.mp4";
        writeBytes(f3, 2048, 'C');
        std::wstring outP3, outN3;
        assert(qmMv.MoveFileWithoutOverwrite(f3, mvSave, L"Dance Post (1).mp4", -1, outP3, outN3));
        assert(outN3 == L"Dance Post (2).mp4");

        // D. Verify clean human-readable yt-dlp error extraction (no 35-char tweet ID cutoff)
        assert(QueueManager::FormatYtDlpErrorReason(
            L"ERROR: [twitter] 2135023421238939786: No video could be found in this tweet") ==
            L"No video found (post may be NSFW/age-restricted or require login)");
        assert(QueueManager::FormatYtDlpErrorReason(
            L"ERROR: [generic] 99887766: Unable to extract playlist metadata from page") ==
            L"Unable to extract playlist metadata from page");

        // Cleanup test directory
        DeleteFileW((mvSave + L"\\Dance Post (1).mp4").c_str());
        DeleteFileW((mvSave + L"\\Dance Post (2).mp4").c_str());
        RemoveDirectoryW(mvSave.c_str());
        RemoveDirectoryW(mvStage.c_str());
        RemoveDirectoryW(mvRoot.c_str());

        std::wcout << L"[PASS] Multi-Video Auto-Split Cards, Numbered Naming, Independent Delete & Clean Error Parsing\n";
    }

    // 22. Test Extension Session Cookies (JSON + Netscape validation, expiry/garbage defense, auth classifier, 1-shot safety)
    {
        // A. Valid JSON chrome.cookies.getAll array with mixed valid, session, expired, and malicious entries
        std::string jsonValidCookies =
            "{"
            "\"url\":\"https://x.com/SaphirixAI/status/2135023421238939786\","
            "\"title\":\"Restricted Post\","
            "\"format\":\"auto\","
            "\"cookies\":["
            "  {\"domain\":\".x.com\",\"path\":\"/\",\"secure\":true,\"expirationDate\":4102444800,\"name\":\"auth_token\",\"value\":\"valid_token_abc\"},"
            "  {\"domain\":\"x.com\",\"hostOnly\":true,\"path\":\"/\",\"secure\":true,\"name\":\"ct0\",\"value\":\"csrf_session_xyz\"},"
            "  {\"domain\":\".x.com\",\"path\":\"/\",\"secure\":true,\"expirationDate\":1000000000,\"name\":\"expired_tok\",\"value\":\"old_val\"},"
            "  {\"domain\":\".x.com\",\"path\":\"/\",\"secure\":true,\"expirationDate\":4102444800,\"name\":\"bad_inject\",\"value\":\"evil\\n.evil.com\\tTRUE\\t/\\tTRUE\\t0\\tx\\ty\"},"
            "  {\"domain\":\"nodot\",\"path\":\"/\",\"name\":\"bad_dom\",\"value\":\"123\"}"
            "]"
            "}";
        std::vector<ExternalDownloadRequest> cookieReqs;
        assert(ExternalIPC::ParseDownloadJson(jsonValidCookies, cookieReqs));
        assert(cookieReqs.size() == 1);
        assert(!cookieReqs[0].cookiesNetscape.empty());
        assert(!cookieReqs[0].hadInvalidOrExpiredCookies);
        assert(cookieReqs[0].cookiesNetscape.find("# Netscape HTTP Cookie File\n") == 0);
        assert(cookieReqs[0].cookiesNetscape.find(".x.com\tTRUE\t/\tTRUE\t4102444800\tauth_token\tvalid_token_abc\n") != std::string::npos);
        assert(cookieReqs[0].cookiesNetscape.find("x.com\tFALSE\t/\tTRUE\t0\tct0\tcsrf_session_xyz\n") != std::string::npos);
        assert(cookieReqs[0].cookiesNetscape.find("expired_tok") == std::string::npos);
        assert(cookieReqs[0].cookiesNetscape.find("bad_inject") == std::string::npos);
        assert(cookieReqs[0].cookiesNetscape.find("bad_dom") == std::string::npos);

        // B. All-expired / broken cookie payloads must yield empty Netscape output and set hadInvalidOrExpiredCookies
        std::string jsonExpiredOnly =
            "{\"url\":\"https://x.com/test/status/1\",\"cookies\":[{\"domain\":\".x.com\",\"path\":\"/\",\"expirationDate\":1000000,\"name\":\"old\",\"value\":\"1\"}]}";
        assert(ExternalIPC::ParseDownloadJson(jsonExpiredOnly, cookieReqs));
        assert(cookieReqs.size() == 1);
        assert(cookieReqs[0].cookiesNetscape.empty());
        assert(cookieReqs[0].hadInvalidOrExpiredCookies == true);

        std::string jsonGarbageCookies =
            "{\"url\":\"https://x.com/test/status/2\",\"cookiesTxt\":\"not a valid netscape file at all\\nrandom broken text\"}";
        assert(ExternalIPC::ParseDownloadJson(jsonGarbageCookies, cookieReqs));
        assert(cookieReqs.size() == 1);
        assert(cookieReqs[0].cookiesNetscape.empty());
        assert(cookieReqs[0].hadInvalidOrExpiredCookies == true);

        // C. Netscape string normalization (#HttpOnly_ support + expiry filtering)
        int validCnt = 0, expCnt = 0;
        std::string rawNet =
            "# Netscape HTTP Cookie File\r\n"
            "#HttpOnly_.x.com\tTRUE\t/\tTRUE\t4102444800\tauth_token\tnet_tok\r\n"
            ".x.com\tTRUE\t/\tTRUE\t946684800\tstale_tok\told\r\n"
            "broken\tline\tonly\t4cols\r\n";
        std::string normNet = ExternalIPC::NormalizeNetscapeCookies(rawNet, &validCnt, &expCnt, 1800000000);
        assert(validCnt == 1 && expCnt == 1);
        assert(normNet.find(".x.com\tTRUE\t/\tTRUE\t4102444800\tauth_token\tnet_tok\n") != std::string::npos);
        assert(normNet.find("stale_tok") == std::string::npos);

        // D. Auth / Restriction failure classifier (guest-first safety rules)
        assert(QueueManager::IsAuthOrRestrictionFailure(L"ERROR: [twitter] 2135023421238939786: No video could be found in this tweet", L""));
        assert(QueueManager::IsAuthOrRestrictionFailure(L"ERROR: [twitter] 123: NSFW tweet requires authentication", L""));
        assert(QueueManager::IsAuthOrRestrictionFailure(L"ERROR: [youtube] abc: Sign in to confirm your age", L""));
        assert(QueueManager::IsAuthOrRestrictionFailure(L"ERROR: [youtube] abc: Private video", L""));
        assert(QueueManager::IsAuthOrRestrictionFailure(L"ERROR: [bsky] xyz: Login required", L""));
        assert(QueueManager::IsAuthOrRestrictionFailure(L"HTTP Error 401: Unauthorized", L""));

        // Hard exclusions: MUST NEVER trigger cookie retry on rate limits, 404, 5xx, network errors, or unsupported URLs
        assert(!QueueManager::IsAuthOrRestrictionFailure(L"ERROR: HTTP Error 429: Too Many Requests", L"Blocked (HTTP 429: Rate limited)"));
        assert(!QueueManager::IsAuthOrRestrictionFailure(L"ERROR: Rate limit exceeded; sign in", L""));
        assert(!QueueManager::IsAuthOrRestrictionFailure(L"ERROR: Unsupported URL: https://example.com/", L"Unsupported site/link"));
        assert(!QueueManager::IsAuthOrRestrictionFailure(L"ERROR: Connection reset by peer", L"Connection lost / Network error"));
        assert(!QueueManager::IsAuthOrRestrictionFailure(L"ERROR: HTTP Error 503: Service Unavailable", L""));
        assert(!QueueManager::IsAuthOrRestrictionFailure(L"ERROR: HTTP Error 404: Not Found", L"Video Not Found (404)"));

        // E. 1-Shot safety & memory wipe on manual Retry and Cancel
        QueueManager qmSec;
        qmSec.Init(NULL, appDir);
        qmSec.SetPaused(true);
        int cid = qmSec.AddItem(L"https://x.com/test/status/99", L"SecClip", 0, appDir + L"\\Downloads", L"", normNet, false);
        auto secItem = qmSec.GetItemById(cid);
        assert(secItem != nullptr && !secItem->sessionCookiesNetscape.empty());
        secItem->status = ItemStatus::Failed;
        assert(qmSec.RetryItem(cid));
        assert(secItem->sessionCookiesNetscape.empty()); // Manual retry never reuses stale session cookies

        int cid2 = qmSec.AddItem(L"https://x.com/test/status/100", L"SecClip2", 0, appDir + L"\\Downloads", L"", normNet, false);
        auto secItem2 = qmSec.GetItemById(cid2);
        assert(secItem2 != nullptr && !secItem2->sessionCookiesNetscape.empty());
        qmSec.CancelItem(cid2);
        assert(secItem2->sessionCookiesNetscape.empty()); // Cancel wipes cookies from memory immediately

        std::wcout << L"[PASS] Extension Session Cookies (validation, expiry defense, auth classifier & 1-shot safety)\n";
    }

    // 23. Test Default Sequential Concurrency, Active Cookie Dispatch Gate, Serialization & 5s Anti-Bot Cooldown
    {
        QueueManager qmAntiBot;
        qmAntiBot.Init(NULL, appDir);
        assert(qmAntiBot.GetMaxConcurrent() == 1);      // Default Sequential (1)
        assert(qmAntiBot.GetCookieCooldownMs() == 5000); // Default 5-second cooldown
        assert(!qmAntiBot.IsCookieDownloadActive());

        // Set Parallel=4 and verify active cookie download STILL holds ProcessQueue from dispatching extra items
        qmAntiBot.SetMaxConcurrent(4);
        qmAntiBot.SetCookieCooldownMs(300); // Shortened for fast deterministic test timing

        int idA = qmAntiBot.AddItem(L"https://x.com/test/status/201", L"CookieA", 0, appDir + L"\\Downloads");
        auto itemA = qmAntiBot.GetItemById(idA);
        assert(itemA != nullptr);

        assert(qmAntiBot.AcquireCookieSessionSlot(itemA));
        assert(qmAntiBot.IsCookieDownloadActive());

        // Even with Parallel=4 and queue unpaused, ProcessQueue MUST hold new queued items while cookie slot is active
        int idHeld = qmAntiBot.AddItem(L"https://x.com/test/status/202", L"HeldWhileCookie", 0, appDir + L"\\Downloads");
        qmAntiBot.ProcessQueue();
        QueueItemSnapshot heldSnap;
        assert(qmAntiBot.GetItemSnapshot(idHeld, heldSnap));
        assert(heldSnap.status == ItemStatus::Queued);

        // Verify second worker strictly waits for ReleaseCookieSessionSlot() + full cooldown (never overlaps!)
        int idB = qmAntiBot.AddItem(L"https://x.com/test/status/203", L"CookieB", 0, appDir + L"\\Downloads");
        auto itemB = qmAntiBot.GetItemById(idB);
        std::atomic<bool> bAcquired{false};
        std::atomic<long long> elapsedSinceReleaseMs{0};
        std::chrono::steady_clock::time_point releaseTime;

        std::thread waiterB([&]() {
            bool ok = qmAntiBot.AcquireCookieSessionSlot(itemB);
            if (ok) {
                auto gotAt = std::chrono::steady_clock::now();
                elapsedSinceReleaseMs = std::chrono::duration_cast<std::chrono::milliseconds>(gotAt - releaseTime).count();
                bAcquired = true;
                qmAntiBot.ReleaseCookieSessionSlot();
            }
        });

        Sleep(120);
        assert(!bAcquired.load()); // Strictly blocked while itemA holds cookie slot!

        releaseTime = std::chrono::steady_clock::now();
        qmAntiBot.ReleaseCookieSessionSlot();
        waiterB.join();

        assert(bAcquired.load());
        assert(elapsedSinceReleaseMs.load() >= 250); // Enforced 300ms cooldown after itemA finished!

        // Verify Cancel wakes a worker waiting inside a long cooldown instantaneously (< 300ms)
        qmAntiBot.SetCookieCooldownMs(5000);
        assert(qmAntiBot.AcquireCookieSessionSlot(itemA));
        qmAntiBot.ReleaseCookieSessionSlot(); // Starts 5000ms cooldown

        int idC = qmAntiBot.AddItem(L"https://x.com/test/status/204", L"CookieCancel", 0, appDir + L"\\Downloads");
        auto itemC = qmAntiBot.GetItemById(idC);
        itemC->status = ItemStatus::Downloading;
        std::atomic<bool> cResult{true};
        auto cancelStart = std::chrono::steady_clock::now();
        std::thread waiterC([&]() {
            cResult = qmAntiBot.AcquireCookieSessionSlot(itemC);
        });
        Sleep(80);
        qmAntiBot.CancelItem(idC);
        waiterC.join();
        auto cancelElapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - cancelStart).count();
        assert(cResult.load() == false);
        assert(cancelElapsed < 1500); // Woke up cleanly without waiting 5 seconds!

        qmAntiBot.Shutdown();
        std::wcout << L"[PASS] Default Sequential Concurrency, Cookie Serialization Gate, 5s Cooldown & Instant Cancel\n";
    }

    std::wcout << L"\nALL 23 UNIT TESTS PASSED SUCCESSFULLY!\n";
    return 0;
}
