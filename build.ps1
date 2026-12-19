param(
    [ValidateSet('Release','Debug')][string]$Config = 'Release',
    [string]$WinZeroDir,
    [string]$Prefix,
    [string]$Build,
    [switch]$Setup,
    [switch]$FetchSdk,
    [switch]$UiTests,
    [switch]$Clean
)
$ErrorActionPreference = 'Stop'
$msvc = Join-Path $PSScriptRoot 'tools/msvc.cmd'
if (!$Build) { $Build = Join-Path $PSScriptRoot "build/$Config" }
if ($FetchSdk) {
    if ($Prefix -or $WinZeroDir -or $Config -ne 'Release') {
        throw 'Use -FetchSdk alone for the Release SDK. For Debug use -WinZeroDir with WinZero source.'
    }
    $deps = (New-Item -ItemType Directory -Force -Path "$PSScriptRoot/build/dependencies").FullName
    $file = 'WinZero-SDK-1.2.1-x64.zip'
    $zip = Join-Path $deps $file
    if (!(Test-Path -LiteralPath $zip)) {
        & curl.exe -q -fsSL --retry 3 --proto '=https' --proto-redir '=https' "https://github.com/beanbo/WinZero/releases/download/v1.2.1/$file" -o $zip
        if ($LASTEXITCODE) { throw 'WinZero SDK download failed' }
    }
    if ((Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash -ne '55c36d01a4bb1ed23669935c2b1d4afb3feed8cb1d256a37281b5780873cda73') {
        throw "Unexpected SDK checksum. Check $zip"
    }
    $Prefix = Join-Path $deps 'WinZero-1.2.1'
    Expand-Archive -LiteralPath $zip -DestinationPath $Prefix -Force
}
if ($Prefix -and $WinZeroDir) { throw 'Choose either an installed SDK or the WinZero source directory.' }
$options = @("-DCMAKE_BUILD_TYPE=$Config")
if ($WinZeroDir) { $options += "-DWINZERO_DIR=$WinZeroDir" }
if ($Prefix) { $options += @("-DCMAKE_PREFIX_PATH=$Prefix",'-DWINZERO_DIR:PATH=', '-UWinZero_DIR') }
if ($UiTests) { $options += '-DHPC_UI_TESTS=ON' }
if ($Setup) {
    $name = [regex]::Match((Get-Content "$PSScriptRoot/CMakeLists.txt" -Raw),'project\(([\w-]+)').Groups[1].Value
    $options += "-D${name}_BUILD_SETUP=ON"
}
if ($Clean) { $options += '--fresh' }
& $msvc cmake -S $PSScriptRoot -B $Build -G Ninja @options
if ($LASTEXITCODE) { throw 'CMake configure failed' }
& $msvc cmake --build $Build --parallel 6
if ($LASTEXITCODE) { throw 'Compilation failed' }
