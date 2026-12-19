#include <cassert>
#include <iostream>
#include <fstream>
#include <windows.h>
#include "../src/utils.h"
#include "../src/queue_manager.h"
#include "../src/config.h"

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
    assert(Utils::SanitizeFilename(L"Invalid:<>*?\"|Name") == L"Invalid_Name");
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
    assert(cm.GetConfig().maxConcurrent == 2); // Reset to 2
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
    assert(cm.GetConfig().maxConcurrent == 2);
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
        auto rContact = Utils::InspectPathForWindowsBugs(L"C:\\Contact\\test.txt", false);
        assert(!rContact.HasErrors());

        // 9e. MAX_PATH (> 240 chars for directory)
        std::wstring longDir = L"C:\\";
        while (longDir.length() < 245) {
            longDir += L"VeryLongDirectoryName\\";
        }
        auto rLong = Utils::InspectPathForWindowsBugs(longDir, true);
        assert(rLong.HasErrors());

        // 9f. Non-ASCII characters (e.g. Cyrillic/CJK)
        auto rCyrillic = Utils::InspectPathForWindowsBugs(L"C:\\Users\\Иван\\Downloads", true);
        assert(rCyrillic.HasWarnings());
        assert(!rCyrillic.HasErrors()); // Warning, not Error

        // 9g. Shell hazard character '%'
        auto rPercent = Utils::InspectPathForWindowsBugs(L"C:\\Downloads\\%20Folder", true);
        assert(rPercent.HasWarnings());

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
        assert(itm1->statusText == L"Cancelled");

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

    // 12. Test Universal Basic Character Sanitization & Pre-Download Name Synchronization
    {
        // Only a-z, A-Z, 0-9, . and _ are kept, all others collapsed into safe _
        assert(Utils::SanitizeFilename(L"My Video 1.mp4") == L"My_Video_1.mp4");
        assert(Utils::SanitizeFilename(L"Video: Part 1 [HD] (2026)") == L"Video_Part_1_HD_2026");
        assert(Utils::SanitizeFilename(L"Special!@#$%^&*()_+Symbols") == L"Special_Symbols");
        assert(Utils::SanitizeFilename(L"Spaces   and   Tabs\t\r\n") == L"Spaces_and_Tabs");
        assert(Utils::SanitizeFilename(L"__test..name__") == L"test..name");
        assert(Utils::SanitizeFilename(L"CON") == L"_CON");

        // Verify pre-download name synchronization in QueueManager::AddItem
        QueueManager qm;
        qm.Init(NULL, appDir);
        int itemId = qm.AddItem(L"https://example.com/test", L"Episode 1: Pilot [1080p]", 0, appDir + L"\\Downloads");
        assert(itemId > 0);

        auto itm = qm.GetItemById(itemId);
        assert(itm != nullptr);
        // Before download starts, customFilename, displayTitle, and finalFilename are already synchronized!
        assert(itm->customFilename == L"Episode_1_Pilot_1080p");
        assert(itm->displayTitle == L"Episode_1_Pilot_1080p");
        assert(itm->finalFilename == L"Episode_1_Pilot_1080p");

        std::wcout << L"[PASS] Universal Basic Character Sanitization & Pre-Download Name Sync\n";
    }

    // 13. Test Extension Extraction, URL Title Extraction, and QueueManager::RenameItem
    {
        // A. Utils::GetFileExtension tests
        assert(Utils::GetFileExtension(L"htez6.mp4") == L".mp4");
        assert(Utils::GetFileExtension(L"C:\\Downloads\\video.mkv") == L".mkv");
        assert(Utils::GetFileExtension(L"no_extension") == L"");
        assert(Utils::GetFileExtension(L"C:\\folder.with.dot\\video") == L"");
        assert(Utils::GetFileExtension(L"archive.tar.gz") == L".gz");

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

        // Test 2: Rename with typing .mp4 extension -> does NOT produce .mp4.mp4!
        ok = qm.RenameItem(itemId, L"second_name.mp4", &err);
        assert(ok);
        assert(itm->finalFilename == L"second_name.mp4");
        assert(itm->displayTitle == L"second_name.mp4");
        assert(Utils::FileExists(testDir + L"\\second_name.mp4"));
        assert(!Utils::FileExists(testDir + L"\\renamed_video.mp4"));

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

    std::wcout << L"\nALL 15 UNIT TESTS PASSED SUCCESSFULLY!\n";
    return 0;
}
