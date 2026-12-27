# Build and exercise the NSIS wizard with a unique HKCU subtree and shortcuts
# in build/. Does not install, alter default apps, or register a live extension.
[CmdletBinding()]
param([string]$PreviousSetup)
$ErrorActionPreference="Stop"

. "$PSScriptRoot\test-support.ps1"
$testGuard=Enter-TestIsolation
try {
$root=Split-Path -Parent $PSScriptRoot
$ownsLab=$false
Push-Location $root
try {
    $env:NSFW_TEST_PORTABLE='1'
    $labId=[guid]::NewGuid().ToString('N')
    $work="$root\build\release-$labId"
    $reg="Software\NSFWZip-Test-$labId"
    if ((Test-Path -LiteralPath $work) -or (Test-Path -LiteralPath "HKCU:\$reg")) { throw 'Lab already exists' }
    $ownsLab=$true
    & "$root\scripts\build-release.ps1" -Lab -LabId $labId -ReuseBuild -PreviousSetup $PreviousSetup
    if ((Get-Content "$work\LAB" -Raw) -ne $labId) { throw 'Lab build not found' }
    $env:SANDBOX=$work
    if ($PreviousSetup -and !(Test-Path -LiteralPath "$work\previous-setup.exe")) { throw 'Missing upgrade fixture' }
    $env:NSFW_LAB_SETUP=(Get-FileHash -LiteralPath (Get-ChildItem -LiteralPath "$work\out" -Filter '*-x64.exe').FullName).Hash
    $env:NSFW_LAB_PREVIOUS=if ($PreviousSetup) { (Get-FileHash -LiteralPath "$work\previous-setup.exe").Hash } else { $null }
    python -X utf8 tests/test-setup.py
    if ($LASTEXITCODE) { throw 'Installer tests failed' }
    $vswhere=Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
    $vs=& $vswhere -latest -products '*' -version '[17.0,18.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    $vars="$vs\VC\Auxiliary\Build\vcvars64.bat"
    Invoke-RegistryProbe $vars portable
    Assert-TestHostUnchanged $testGuard.Stamp
    Push-Location $work
    try {
        $cl='call "' + $vars + '" && cl /nologo /D_WIN32_WINNT=0x0A00 /DWINVER=0x0A00 /DNSFWZIP_PORTABLE /MT /EHsc /Gy /I"'+$root+'" '
        & $env:ComSpec /d /c ($cl + '/utf-8 /Fe:"'+$work+'\shell-portable.exe" "'+$root+'\tests\shell-layout.cpp" shell32.lib user32.lib ole32.lib uuid.lib')
        if ($LASTEXITCODE) {throw 'Portable menu probe compile failed'}
    } finally {Pop-Location}
    python -X utf8 tests/test-portable.py
    if ($LASTEXITCODE) { throw 'Portable tests failed' }
} finally {
    if ($ownsLab -and $reg -match '^Software\\NSFWZip-Test-[0-9a-f]{32}$' -and
        (Test-Path -LiteralPath "$work\LAB") -and (Get-Content "$work\LAB" -Raw) -eq $labId) {
        [Microsoft.Win32.Registry]::CurrentUser.DeleteSubKeyTree($reg,$false)
    }
    Pop-Location
}
} finally {
    Exit-TestIsolation $testGuard
}
