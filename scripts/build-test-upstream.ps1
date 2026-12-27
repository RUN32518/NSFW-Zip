# UI comparison only. Build a separate copy with file-backed preferences, never in dist.
[CmdletBinding()]
param([string]$VisualStudioPath)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$rev='d3296e39e1f1f92c7b41c0c3848e65640428d42d'
if ((git -C $root rev-parse --verify '26.06^{commit}') -ne $rev) {throw 'Expected pinned 26.06 sources'}
if (!$VisualStudioPath) {
    $vswhere=Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
    $VisualStudioPath=& $vswhere -latest -products '*' -version '[17.0,18.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
}
$vars=Join-Path $VisualStudioPath 'VC\Auxiliary\Build\vcvars64.bat'
$work=Join-Path $root ('build\test-upstream-'+[guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path "$work\app" | Out-Null
git -C $root archive --format=tar "--output=$work\src.tar" $rev CPP C Asm
if ($LASTEXITCODE) { throw 'Cannot export upstream' }
tar.exe -C $work -xf "$work\src.tar"
if ($LASTEXITCODE) { throw 'Cannot unpack upstream' }
$registry="$work\CPP\Windows\Registry.cpp"
$src=[IO.File]::ReadAllText($registry)
$entry='  MY_ASSUME(parentKey != NULL);'
if ($src.Split([string[]]@($entry),[StringSplitOptions]::None).Length -ne 3) {throw 'CKey changed'}
$redirect=@'
  if (parentKey == HKEY_CURRENT_USER) {
    static HKEY lab = OpenTestProfile();
    if (!lab) return ERROR_ACCESS_DENIED;
    parentKey = lab;
  }
'@
$open=@'
static HKEY OpenTestProfile()
{
  HMODULE module = NULL;
  wchar_t file[MAX_PATH];
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
      GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)&OpenTestProfile, &module))
    return NULL;
  const DWORD n = GetModuleFileNameW(module, file, MAX_PATH);
  if (!n || n >= MAX_PATH) return NULL;
  wchar_t *name = wcsrchr(file, L'\\');
  const wchar_t leaf[] = L"\\UpstreamTest.dat";
  if (!name || (size_t)(name-file) + sizeof(leaf)/sizeof(*leaf) > MAX_PATH) return NULL;
  lstrcpyW(name, leaf);
  typedef LSTATUS (WINAPI *Load)(LPCWSTR,PHKEY,REGSAM,DWORD,DWORD);
  Load load=Z7_GET_PROC_ADDRESS(Load, GetModuleHandleW(L"advapi32.dll"), "RegLoadAppKeyW");
  HKEY key = NULL;
  if (!load || load(file, &key, KEY_ALL_ACCESS, 0, 0)) return NULL;
  return key;
}

'@
[IO.File]::WriteAllText($registry,$src.Replace($entry,$redirect).Replace('LONG CKey::Create(', $open+'LONG CKey::Create('))
foreach ($file in 'FileManager\RegistryUtils.cpp','FileManager\ViewSettings.cpp','Common\ZipRegistry.cpp') {
    $path="$work\CPP\7zip\UI\$file"
    $src=[IO.File]::ReadAllText($path)
    if (!$src.Contains('TEXT("7-Zip")')) { throw "Unexpected registry prefix: $file" }
    [IO.File]::WriteAllText($path,$src.Replace('TEXT("7-Zip")','TEXT("7-Zip-UpstreamTest")'))
}
foreach ($pair in @('GUI/7zG.exe','FileManager/7zFM.exe','Explorer/7-zip.dll')) {
    $dir,$name=$pair.Split('/')
    Push-Location "$work\CPP\7zip\UI\$dir"
    try {
        & $env:ComSpec /d /c ('call "'+$vars+'" && nmake /NOLOGO PLATFORM=x64') *> "$work\$dir.log"
        if ($LASTEXITCODE) {Get-Content "$work\$dir.log" -Tail 8; throw "Build failed in $dir"}
        Copy-Item -LiteralPath "x64\$name" -Destination "$work\app"
    } finally {Pop-Location}
}
foreach ($file in '7z.exe','7z.dll') {
    Copy-Item -LiteralPath "$root\dist\7zip-26.06-x64\$file" -Destination "$work\app"
}
Get-ChildItem -LiteralPath "$work\app" -File | Get-FileHash |
    Select-Object Hash,@{n='File';e={Split-Path -Leaf $_.Path}} | Export-Csv "$work\SHA256.csv"
Write-Host "Isolated 26.06 UI build: $work"
