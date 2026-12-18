# Build and exercise the NSIS wizard with a unique HKCU subtree and shortcuts
# in build/. Does not install, alter default apps, or register a live extension.
[CmdletBinding()]
param()
$ErrorActionPreference="Stop"
$root=Split-Path -Parent $PSScriptRoot
$before=$env:SANDBOX
$priorIsolation=$env:NSFW_TEST_PORTABLE
Push-Location $root
try {
    $env:NSFW_TEST_PORTABLE='0'
    $labId=[guid]::NewGuid().ToString('N')
    $work="$root\build\release-$labId"
    $reg="Software\NSFWZip-Test-$labId"
    if ((Test-Path -LiteralPath $work) -or (Test-Path -LiteralPath "HKCU:\$reg")) { throw 'Lab already exists' }
    & "$root\scripts\build-release.ps1" -Lab -LabId $labId -ReuseBuild
    if ((Get-Content "$work\LAB" -Raw) -ne $labId) { throw 'Lab build not found' }
    $env:SANDBOX=$work
    python -X utf8 tests/test-setup.py
    if ($LASTEXITCODE) { throw 'Installer tests failed' }
    $vswhere=Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
    $vs=& $vswhere -latest -products '*' -version '[17.0,18.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    $vars="$vs\VC\Auxiliary\Build\vcvars64.bat"
    $port=(Get-ChildItem "$root\build\portable-*" -Directory | Sort-Object Name -Descending | Select-Object -First 1).FullName
    Push-Location "$port\CPP\7zip\UI\FileManager\x64"
    try {
        $cl='call "' + $vars + '" && cl /nologo /D_WIN32_WINNT=0x0A00 /DWINVER=0x0A00 /DNSFWZIP_PORTABLE /MT /EHsc /Gy /I"'+$root+'" '
        & $env:ComSpec /d /c ($cl + '"'+$root+'\tests\desktop-registry.cpp" RegistryAssociations.obj RegistryContextMenu.obj RegistryUtils.obj MyString.obj MyVector.obj IntToString.obj StringConvert.obj StringToInt.obj Registry.obj StdAfx.obj /link /OPT:REF oleaut32.lib advapi32.lib user32.lib')
        if ($LASTEXITCODE) {throw 'Portable registry probe compile failed'}
        Copy-Item .\desktop-registry.exe -Destination "$work\portable-registry.exe"
        & "$work\portable-registry.exe" "$work\portable\NSFW-ZipShell.dll"
        if ($LASTEXITCODE) {throw 'Portable registry test failed'}
        & $env:ComSpec /d /c ($cl + '/utf-8 /Fe:"'+$work+'\shell-portable.exe" "'+$root+'\tests\shell-layout.cpp" shell32.lib user32.lib ole32.lib uuid.lib')
        if ($LASTEXITCODE) {throw 'Portable menu probe compile failed'}
    } finally {Pop-Location}
    python -X utf8 tests/test-portable.py
    if ($LASTEXITCODE) { throw 'Portable tests failed' }
} finally {
    if ($reg -match '^Software\\NSFWZip-Test-[0-9a-f]{32}$' -and
        (Test-Path -LiteralPath "$work\LAB") -and (Get-Content "$work\LAB" -Raw) -eq $labId) {
        [Microsoft.Win32.Registry]::CurrentUser.DeleteSubKeyTree($reg,$false)
    }
    $env:SANDBOX=$before
    $env:NSFW_TEST_PORTABLE=$priorIsolation
    Pop-Location
}
