# Building HPControl

Use Windows 11 x64, Visual Studio 2022 17.14 with Desktop development with C++, the Windows 11 SDK including C++/WinRT, CMake 3.25 or newer, Ninja, PowerShell 7 and Git. The included Visual Studio bootstrap locates CMake and Ninja from the C++ workload.

## Release

From the repository root in PowerShell, run

```powershell
./build.ps1 -Config Release -FetchSdk -Setup -UiTests
```

This downloads the [WinZero 1.2.1 SDK](https://github.com/beanbo/WinZero/releases/tag/v1.2.1), checks its pinned SHA-256 and extracts it under `build/dependencies`. The app and per-user installer are `build/Release/HPControl.exe` and `build/Release/HPControl-Setup.exe`. To use a previously extracted release SDK, replace `-FetchSdk` with `-Prefix C:\deps\WinZero`.

## Debug and offline source builds

Use a checkout of the matching SDK source for a Debug build. An existing sibling clone works offline.

```powershell
git clone --branch v1.2.1 --depth 1 https://github.com/beanbo/WinZero.git ../WinZero
./build.ps1 -Config Debug -WinZeroDir ../WinZero -UiTests
```

The optional ignored file `.winzero-local` can hold an absolute WinZero source path. Choose a fresh build directory when changing SDK configurations.

## Tests

```powershell
./tools/msvc.cmd ctest --test-dir build/Release --output-on-failure
```

Run the full suite in an interactive test profile with the English and Russian Windows OCR components installed. The tests use synthetic documents and a simulated scanner transport. They open test windows and temporarily register keyboard shortcuts. The unit test reads the local Windows printer list. The hosted workflow runs the unit and offscreen UI checks. For a test with Microsoft Print to PDF in a disposable Windows profile, run `HPControl_documents.exe` and then `HPControl_ui_tests.exe --virtual-print` from the build directory.

Recreate the README images from the normal renderer with `./build/Release/HPControl_ui_tests.exe --readme docs/images/hpcontrol`. The command uses synthetic data. Keep live printer captures, local settings, scanned documents and device diagnostics out of the repository.

## Packaging

After a Release build with `-Setup`, run `./tools/package.ps1 -Tag v1.1.0` with an unused `dist` directory. The script checks the architecture, version resources and installer payload manifest. It copies the two executables and dependency notices and creates `SHA256SUMS`. To check a downloaded executable, compare the output of `Get-FileHash -Algorithm SHA256` for that file with its line in the release checksums.
