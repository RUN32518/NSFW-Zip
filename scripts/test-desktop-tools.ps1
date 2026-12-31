# Private profile for the installed edition. Use synthetic archives only.
[CmdletBinding()]
param([string]$VisualStudioPath)
$ErrorActionPreference = 'Stop'

. "$PSScriptRoot\test-support.ps1"
$testGuard=Enter-TestIsolation
try {
$root = Split-Path -Parent $PSScriptRoot
if (!$VisualStudioPath) {
    $vswhere = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
    $VisualStudioPath = & $vswhere -latest -products '*' -version '[17.0,18.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
}
$vars = Join-Path $VisualStudioPath 'VC\Auxiliary\Build\vcvars64.bat'
$work = "$root\build\desktop-tools-$([guid]::NewGuid().ToString('N'))"
New-Item -ItemType Directory -Path $work | Out-Null
foreach ($folder in 'C','CPP','Asm') {
    Copy-Item -LiteralPath "$root\$folder" -Destination $work -Recurse
}
Push-Location "$work\CPP\7zip\UI\FileManager"
try {
    # Separate test product identity even if the hive cannot be loaded.
    $identity = (Resolve-Path ../../../../C/NsfwZip.h).Path
    $src = [IO.File]::ReadAllText($identity)
    $reg = '#define NSFWZIP_REGISTRY "Software\\" NSFWZIP_NAME'
    if (!$src.Contains($reg)) { throw 'Registry identity changed' }
    [IO.File]::WriteAllText($identity,$src.Replace($reg,'#define NSFWZIP_REGISTRY "Software\\NSFW-Zip-TransferLab"'))
    # No path to the installed password store, even if a test accidentally opens the manager.
    $vault=(Resolve-Path Vault.cpp).Path
    $src=[IO.File]::ReadAllText($vault)
    $start=$src.IndexOf('static wstring Path() {')
    $end=$src.IndexOf('struct Blob {')
    if ($start -lt 0 -or $end -le $start) { throw 'Vault entry changed' }
    $pathCode='static wstring Path() { wchar_t p[MAX_PATH]; DWORD n=GetEnvironmentVariableW(L"NSFW_TEST_HIVE",p,MAX_PATH); return n && n<MAX_PATH ? wstring(p)+L".test-vault" : wstring(); }'
    [IO.File]::WriteAllText($vault,$src.Substring(0,$start)+$pathCode+[Environment]::NewLine+$src.Substring($end))
    # Redirect CKey itself. A process-wide override can be reset by a file dialog.
    $file = (Resolve-Path ../../../Windows/Registry.cpp).Path
    $src = [IO.File]::ReadAllText($file)
    $entry = '  MY_ASSUME(parentKey != NULL);'
    if ($src.Split([string[]]@($entry),[StringSplitOptions]::None).Length -ne 3) { throw 'Registry entry points changed' }
    $stub = @"
  if (parentKey==HKEY_CURRENT_USER) {
    extern HKEY transferLab;
    if (!transferLab) return ERROR_ACCESS_DENIED;
    parentKey=transferLab;
  }
"@
    [IO.File]::WriteAllText($file,$src.Replace($entry,$stub))
    [IO.File]::AppendAllText($file,[Environment]::NewLine+'HKEY transferLab=NULL;')
    $file = (Resolve-Path FM.cpp).Path
    $src = [IO.File]::ReadAllText($file)
    $pos = $src.IndexOf('static int WINAPI WinMain2(int nCmdShow)')
    if ($pos -lt 0) { throw 'FM startup changed' }
    $stub = @"

  wchar_t hive[MAX_PATH];
  DWORD hiveLength=GetEnvironmentVariableW(L"NSFW_TEST_HIVE",hive,MAX_PATH);

  typedef LSTATUS (WINAPI *LoadFn)(LPCWSTR, PHKEY, REGSAM, DWORD, DWORD);
  LoadFn loadHive=Z7_GET_PROC_ADDRESS(LoadFn,GetModuleHandleW(L"advapi32.dll"),"RegLoadAppKeyW");
  if (!loadHive || !hiveLength || hiveLength>=MAX_PATH || loadHive(hive,&transferLab,KEY_ALL_ACCESS,0,0)) return 2;

"@
    [IO.File]::WriteAllText($file,$src.Insert($src.IndexOf('{',$pos)+1,$stub).Insert($pos,'extern HKEY transferLab;'+[Environment]::NewLine))
    $file = (Resolve-Path TransferSettings.cpp).Path
    $src = [IO.File]::ReadAllText($file)
    $entry = '  if (v.empty()) {'
    if (!$src.Contains($entry)) { throw 'Transfer write changed' }
    $fault = '  if (!wcscmp(f.name,L"ThumbnailSize") && GetEnvironmentVariableW(L"NSFW_FAIL_WRITE",NULL,0)) return false;'
    [IO.File]::WriteAllText($file,$src.Replace($entry,$fault+[Environment]::NewLine+$entry))
    # Fail only in the private test build, after earlier values on the page were written.
    $file = (Resolve-Path PageSettings.h).Path
    $src = [IO.File]::ReadAllText($file)
    $entry = '    bool Write(HKEY key,const wchar_t *name) const {'
    if (!$src.Contains($entry)) { throw 'Page settings write changed' }
    $fault = @'
      wchar_t target[64]={};
      if (GetEnvironmentVariableW(L"NSFW_FAIL_WRITE",target,64) &&
          (!wcscmp(name,target) || (!wcscmp(target,L"rollback") &&
          (!wcscmp(name,L"PreviewUncertain") || (!present && !wcscmp(name,L"PasswordCP")))))) return false;
'@
    [IO.File]::WriteAllText($file,$src.Replace($entry,$entry+[Environment]::NewLine+$fault))
    & $env:ComSpec /d /c ('call "' + $vars + '" && nmake /NOLOGO PLATFORM=x64') *> "$work\compile.log"
    if ($LASTEXITCODE) { throw "Test build failed. See $work\compile.log" }
    $engine = (Resolve-Path x64\NSFW-Zip.exe).Path
} finally { Pop-Location }
Push-Location $root
try {
    $env:NSFW_TRANSFER_ENGINE=(Get-FileHash -LiteralPath $engine).Hash
    python -X utf8 tests/test-desktop-tools.py $engine
    if ($LASTEXITCODE) { throw 'Desktop integration tests failed' }
} finally { Pop-Location }
} finally {
    Exit-TestIsolation $testGuard
}
