@echo off
setlocal
cd /d "%~dp0"

echo ==========================================
echo    Building AVD (Advanced Video Downloader)
echo ==========================================
echo.

REM Fallback for local MinGW installation if not already in PATH
where g++ >nul 2>nul
if %errorlevel% neq 0 (
    if exist "E:\Programki\mingw64\bin\g++.exe" (
        set "PATH=E:\Programki\mingw64\bin;%PATH%"
    )
)

REM Icon detection: Check for app.ico in project root or res/ folder
if exist "app.ico" (
    if not exist "res\app.ico" (
        copy /y "app.ico" "res\app.ico" >nul
    )
)

if exist "res\app.ico" (
    echo [ICON] Found res\app.ico - Custom application icon will be embedded.
    set "RC_ICON_FLAG=-DHAVE_APP_ICON -Ires"
) else (
    echo [ICON] No app.ico found - Building cleanly with default system icon.
    set "RC_ICON_FLAG="
)

where cmake >nul 2>nul
if %errorlevel% equ 0 (
    echo Using CMake build system...
    if not exist build mkdir build
    cmake -B build -G "Ninja" -DCMAKE_BUILD_TYPE=Release
    if %errorlevel% neq 0 (
        echo Ninja not available or failed, trying MinGW Makefiles...
        cmake -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
    )
    cmake --build build --config Release
    if %errorlevel% equ 0 (
        echo.
        echo ==========================================
        echo    Build Success! Output: AVD.exe
        echo ==========================================
        goto :done
    )
    echo CMake build failed, attempting direct g++ fallback...
)

echo.
echo Fallback: Compiling directly with g++ and windres...
where g++ >nul 2>nul
if %errorlevel% neq 0 (
    echo Error: g++ compiler not found in PATH!
    goto :error
)

if not exist obj mkdir obj
windres %RC_ICON_FLAG% -i res/resource.rc -o obj/resource.o -O coff
if %errorlevel% neq 0 (
    echo Error: Resource compilation failed!
    goto :error
)

g++ -O2 -std=c++17 -mwindows -static -static-libgcc -static-libstdc++ -s ^
    src/main.cpp src/dialogs.cpp src/queue_manager.cpp src/card_list_view.cpp src/dep_checker.cpp src/config.cpp src/utils.cpp src/external_ipc.cpp obj/resource.o ^
    -lcomctl32 -lshlwapi -lshell32 -lole32 -luuid -lcomdlg32 -lwinhttp -lws2_32 ^
    -o AVD.exe

if %errorlevel% neq 0 (
    echo Error: g++ linking failed!
    goto :error
)

echo.
echo ==========================================
echo    Build Success! Output: AVD.exe
echo ==========================================
goto :done

:error
echo.
echo ==========================================
echo    BUILD FAILED!
echo ==========================================
echo Please review the error messages above.
echo.
pause
endlocal
exit /b 1

:done
echo.
echo Done! You can now launch AVD.exe.
echo.
pause
endlocal
exit /b 0
