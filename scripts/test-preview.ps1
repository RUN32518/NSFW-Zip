# Run against a fresh portable build. No shell registration, no installed profile.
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
$work = "$root\build\preview-engine-$([guid]::NewGuid().ToString('N'))"
New-Item -ItemType Directory -Path $work | Out-Null
foreach ($folder in 'C','CPP','Asm') {
    Copy-Item -LiteralPath "$root\$folder" -Destination $work -Recurse
}
Push-Location "$work\CPP\7zip\UI\FileManager"
try {
    # Keep the real 7-Zip open/password path, stopping just before the OS
    # file association would launch a user's personal viewer.
    $openFile = (Resolve-Path PanelItemOpen.cpp).Path
    $openSrc = [IO.File]::ReadAllText($openFile)
    $launch = '  CTmpProcessInfoRelease tmpProcessInfoRelease(*tpi);'
    if (!$openSrc.Contains($launch)) { throw 'Preview test handoff changed' }
    [IO.File]::WriteAllText($openFile,$openSrc.Replace($launch, '  if (!editMode) return;' + [Environment]::NewLine + $launch))
    # Request a list infotip inside this test copy, without moving the user's
    # pointer. A fresh batch lets us observe Loading before the next UI tick.
    $panel = (Resolve-Path Panel.cpp).Path
    $src = [IO.File]::ReadAllText($panel)
    $entry = '    case kShiftSelectMessage:'
    if (!$src.Contains($entry)) { throw 'Thumbnail probe entry point changed' }
    $probe = @'
    case WM_APP+821:
    {
      if (lParam) { StopThumbnails(); StartThumbnails(); UpdateThumbnails(); }
      wchar_t text[256]=L"Sample";
      NMLVGETINFOTIPW tip={};
      tip.hdr.hwndFrom=_listView;
      tip.hdr.idFrom=(UINT_PTR)::GetDlgCtrlID(_listView);
      tip.hdr.code=LVN_GETINFOTIPW;
      tip.pszText=text;
      tip.cchTextMax=256;
      tip.iItem=(int)wParam;
      ::SendMessageW(*this,WM_NOTIFY,tip.hdr.idFrom,(LPARAM)&tip);
      return ::SetWindowTextW(*this,text);
    }
'@
    [IO.File]::WriteAllText($panel,$src.Replace($entry,$probe + [Environment]::NewLine + $entry))
    $file = (Resolve-Path FM.cpp).Path
    $src = [IO.File]::ReadAllText($file)
    $entry = 'status = NPreview::ReadMenu(tailString);'
    if (!$src.Contains($entry)) { throw 'Preview test entry point changed' }
    [IO.File]::WriteAllText($file,$src.Replace($entry,'extern int TestPrepareImages(); status = TestPrepareImages();'))
    # Never fall back to an installed viewer if the test path is lost.
    $preview = (Resolve-Path ImagePreview.cpp).Path
    $src = [IO.File]::ReadAllText($preview)
    $fallback = 'return NDesk::FindHoneyview();'
    if (!$src.Contains($fallback)) { throw 'Viewer lookup changed' }
    [IO.File]::WriteAllText($preview,$src.Replace($fallback,'return UString();') +
        [Environment]::NewLine + [IO.File]::ReadAllText("$root\tests\preview-engine.cpp"))
    & $env:ComSpec /d /c ('call "' + $vars + '" && set "CL=/DNSFWZIP_PORTABLE" && nmake /NOLOGO PLATFORM=x64') *> "$work\compile.log"
    if ($LASTEXITCODE) { throw "Preview test build failed. See $work\compile.log" }
    $engine = (Resolve-Path x64\NSFW-Zip.exe).Path
} finally { Pop-Location }
Push-Location $root
try {
    & $env:ComSpec /d /c ('call "' + $vars + '" && cl /nologo /EHsc /utf-8 /DNSFWZIP_PORTABLE /Fo:build\shell-layout-portable.obj /Fe:build\shell-layout-portable.exe tests\shell-layout.cpp shell32.lib user32.lib ole32.lib uuid.lib')
    if ($LASTEXITCODE) { throw 'Shell probe compilation failed' }
    & $env:ComSpec /d /c ('call "' + $vars + '" && cl /nologo /EHsc /utf-8 /DPREVIEW_VIEWER_STUB /Fo:"'+$work+'\viewer.obj" /Fe:"'+$work+'\viewer.exe" tests\preview-engine.cpp')
    if ($LASTEXITCODE) { throw 'Viewer probe compilation failed' }
    $env:NSFW_PREVIEW_ENGINE=(Get-FileHash -LiteralPath $engine).Hash
    $env:NSFW_PREVIEW_VIEWER=(Get-FileHash -LiteralPath "$work\viewer.exe").Hash
    python -X utf8 tests/test-preview.py $engine "$work\viewer.exe"
    if ($LASTEXITCODE) { throw 'Preview tests failed' }
    python -X utf8 tests/test-preview-confirm.py $engine "$work\viewer.exe"
    if ($LASTEXITCODE) { throw 'Preview confirmation tests failed' }
    python -X utf8 tests/test-thumbnails.py
    if ($LASTEXITCODE) { throw 'Thumbnail tests failed' }
    python -X utf8 tests/test-thumbnails.py $engine
    if ($LASTEXITCODE) { throw 'Image double-click test failed' }
} finally { Pop-Location }
} finally {
    Exit-TestIsolation $testGuard
}
