# AVD Windows Resources (`res`)

## Overview
Declares and packages Windows native resources for AVD (Advanced Video Downloader), including application version metadata, custom application icons, common controls v6 manifest, and keyboard accelerator mappings.

## Interface
- `IDI_APP_ICON` (101): Application icon resource identifier [res/resource.h:IDI_APP_ICON]
- `IDR_ACCELERATOR1` (102): Accelerator table resource identifier [res/resource.h:IDR_ACCELERATOR1]
- `IDM_ABOUT` (103): About menu / action identifier [res/resource.h:IDM_ABOUT]
- `IDM_EXIT` (104): Exit menu / action identifier [res/resource.h:IDM_EXIT]
- `ID_ACCEL_CTRLV` (201): Fast clipboard paste accelerator command identifier [res/resource.h:ID_ACCEL_CTRLV]
- `HAVE_APP_ICON`: Conditional compilation macro enabling `app.ico` embedding when present [res/resource.rc:HAVE_APP_ICON]
- `app.manifest`: Application manifest resource (type 24, ID 1) declaring Common Controls 6.0 and UTF-8 / DPI awareness [res/resource.rc:1]
- `VS_VERSION_INFO`: Fixed version info and string metadata block declaring product version 1.0.0.0 [res/resource.rc:VS_VERSION_INFO]

## Invariants
- `None` [res/resource.h, res/resource.rc]

## Side Effects
- `None` [res/resource.h, res/resource.rc]

## Verification
- Run: `cmake --build build --config Release`
