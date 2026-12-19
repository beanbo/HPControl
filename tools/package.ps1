# Package the exact Release binaries. Nothing is signed, installed or published here.
param(
    [string]$Build = "$PSScriptRoot/../build/Release",
    [string]$Out = "$PSScriptRoot/../dist",
    [string]$Tag
)
$ErrorActionPreference = 'Stop'
$app = Get-Item -LiteralPath "$Build/HPControl.exe"
$setup = Get-Item -LiteralPath "$Build/HPControl-Setup.exe"
$version = $app.VersionInfo.ProductVersion
if ($version -notmatch '^\d+\.\d+\.\d+$' -or ($Tag -and $Tag -cne "v$version")) {throw 'Unexpected application version'}
$notice = Get-Item -LiteralPath "$PSScriptRoot/../THIRD-PARTY-NOTICES.txt"
$payload = @(Get-Content -LiteralPath "$Build/generated/HPControl-Setup/Release/SHA256SUMS")
if ($payload.Count -ne 2) {throw 'Unexpected setup payload'}
foreach ($f in @($app,$notice)) {
    $expected = (Get-FileHash -LiteralPath $f.FullName -Algorithm SHA256).Hash.ToLowerInvariant() + '  ' + $f.Name
    if ($expected -cnotin $payload) {throw "Stale setup payload for $($f.Name)"}
}
foreach ($exe in @($app,$setup)) {
    $metadata = $exe.VersionInfo
    if ($metadata.ProductVersion -cne $version -or $metadata.FileVersion -cne $version -or $metadata.OriginalFilename -cne $exe.Name) {
        throw 'Version resource mismatch'
    }
    $bytes = [IO.File]::ReadAllBytes($exe.FullName)
    $nt = [BitConverter]::ToInt32($bytes,60)
    if ([BitConverter]::ToUInt16($bytes,$nt+4) -ne 0x8664) {throw 'Expected x64 executable'}
}
if (Test-Path -LiteralPath $Out) {throw 'Choose a new output directory'}
$target=(New-Item -ItemType Directory -Path $Out).FullName
Copy-Item -LiteralPath $app.FullName -Destination "$target/HPControl-$version-x64.exe"
Copy-Item -LiteralPath $setup.FullName -Destination "$target/HPControl-$version-x64-Setup.exe"
Copy-Item -LiteralPath $notice.FullName -Destination $target
$sums = foreach ($file in (Get-ChildItem -LiteralPath $target -File | Sort-Object Name)) {
    (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash.ToLowerInvariant() + '  ' + $file.Name
}
[IO.File]::WriteAllLines("$target/SHA256SUMS",$sums,[Text.UTF8Encoding]::new($false))
$sums
