# Dot-source in each PowerShell entry point. Only metadata crosses the test boundary.
function Get-TestHostStamp {
    $result = python -B -X utf8 "$PSScriptRoot\..\tests\isolation.py" stamps
    if ($LASTEXITCODE -or !$result) { throw 'Unable to verify test isolation' }
    return $result
}

function Assert-TestHostUnchanged([string]$Before) {
    if (!$Before -or (Get-TestHostStamp) -cne $Before) {
        throw 'Local profile or registration metadata changed. Stop testing. Do not restore automatically.'
    }
}

function New-TestCopy([string]$Kind, [string]$Destination) {
    python -B -X utf8 "$PSScriptRoot\..\tests\isolation.py" $Kind $Destination
    if ($LASTEXITCODE) { throw "Cannot isolate $Kind test copy" }
}

function Get-TestBuildDirectory([string]$Flavor) {
    $stage = Get-ChildItem -LiteralPath "$PSScriptRoot\..\build" -Directory |
        Where-Object { $_.Name -match "^$Flavor-\d{8}-\d{6}-\d{3}$" -and
            !($_.Attributes -band [IO.FileAttributes]::ReparsePoint) -and
            (Test-Path -LiteralPath "$($_.FullName)\SHA256.csv") } |
        Sort-Object Name -Descending | Select-Object -First 1
    if (!$stage) { throw "Build $Flavor first." }
    return $stage.FullName
}

function Enter-TestIsolation {
    $state = @{Stamp=Get-TestHostStamp; Environment=@{}}
    foreach ($key in 'NSFW_APP','NSFW_TEST_PORTABLE','NSFW_LAB_SETUP','NSFW_LAB_PREVIOUS',
                     'NSFW_PREVIEW_ENGINE','NSFW_PREVIEW_VIEWER','NSFW_TRANSFER_ENGINE',
                     'NSFW_TEST_HIVE','NSFW_FAIL_WRITE','NSFW_TEST_LOG','NSFW_FAULT_ENGINE','SANDBOX') {
        $state.Environment[$key] = [Environment]::GetEnvironmentVariable($key)
        Remove-Item -LiteralPath ('Env:'+$key) -ErrorAction SilentlyContinue
    }
    return $state
}

function Exit-TestIsolation($State) {
    foreach ($key in $State.Environment.Keys) {
        if ($null -eq $State.Environment[$key]) {
            Remove-Item -LiteralPath ('Env:'+$key) -ErrorAction SilentlyContinue
        } else {
            [Environment]::SetEnvironmentVariable($key, $State.Environment[$key])
        }
    }
    Assert-TestHostUnchanged $State.Stamp
}

# Compile a disposable shell DLL and registration probe with direct private
# handles. Do not call DllRegisterServer on a distribution DLL.
function Invoke-RegistryProbe([string]$VarsFile, [string]$Flavor) {
    $repo=Split-Path -Parent $PSScriptRoot
    $snapshot=Get-TestBuildDirectory $Flavor
    $lab="$repo\build\registry-probe-$([guid]::NewGuid().ToString('N'))"
    New-Item -ItemType Directory -Path $lab | Out-Null
    foreach ($dir in 'CPP','C','Asm') {Copy-Item -LiteralPath "$repo\$dir" -Destination $lab -Recurse}
    $explorer="$lab\CPP\7zip\UI\Explorer"
    $fm="$lab\CPP\7zip\UI\FileManager"
    $header='#include "'+($repo.Replace('\','/'))+'/tests/private-registry.h"'
    $marker='extern "C" __declspec(dllexport) void NSFWZipTestRegistry() {}'
    foreach ($file in "$explorer\RegistryContextMenu.cpp","$fm\RegistryUtils.cpp") {
        $src=[IO.File]::ReadAllText($file)
        $entry='using namespace NWindows;'
        if (!$src.Contains($entry)) { throw 'Registration source changed' }
        [IO.File]::WriteAllText($file,$src.Replace($entry,$header+[Environment]::NewLine+$entry))
    }
    [IO.File]::AppendAllText("$explorer\RegistryContextMenu.cpp",[Environment]::NewLine+$marker)
    $prior=$env:CL
    Push-Location $explorer
    try {
        $env:CL=if ($Flavor -eq 'portable') { '/DNSFWZIP_PORTABLE' } else { $null }
        & $env:ComSpec /d /c ('call "'+$VarsFile+'" && nmake /NOLOGO PLATFORM=x64') *> "$lab\compile.log"
        if ($LASTEXITCODE) {Get-Content "$lab\compile.log" -Tail 10;throw 'Test shell build failed'}
        Set-Location -LiteralPath $lab
        foreach ($obj in 'RegistryAssociations','MyString','MyVector','IntToString','StringConvert','StringToInt','Registry','StdAfx') {
            Copy-Item -LiteralPath "$snapshot\CPP\7zip\UI\FileManager\x64\$obj.obj" -Destination $lab
        }
        $cl='call "'+$VarsFile+'" && cl /nologo /utf-8 /D_WIN32_WINNT=0x0A00 /DWINVER=0x0A00 /MT /EHsc /Gy /I"'+$repo+'" '
        & $env:ComSpec /d /c ($cl + '"'+$repo+'\tests\desktop-registry.cpp" CPP\7zip\UI\FileManager\RegistryUtils.cpp CPP\7zip\UI\Explorer\RegistryContextMenu.cpp RegistryAssociations.obj MyString.obj MyVector.obj IntToString.obj StringConvert.obj StringToInt.obj Registry.obj StdAfx.obj /link /OPT:REF oleaut32.lib advapi32.lib user32.lib')
        if ($LASTEXITCODE) {throw 'Private registry probe build failed'}
        & "$lab\desktop-registry.exe" "$explorer\x64\NSFW-ZipShell.dll"
        if ($LASTEXITCODE -or !(Test-Path -LiteralPath "$lab\ProbeSettings.dat")) {throw 'Private registry probe failed'}
    } finally {
        $env:CL=$prior
        Pop-Location
    }
}
