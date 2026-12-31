# Always use the portable test harness. -Portable is retained for existing callers.
# Faults builds a separate GUI in build/. Never patch the distribution.
[CmdletBinding()]
param([switch]$Faults, [switch]$Portable, [string]$VisualStudioPath)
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
$priorCL = $env:CL
Push-Location $root
try {
    $env:NSFW_APP = "$root\dist\NSFW-Zip-x64-Portable"
    $env:NSFW_TEST_PORTABLE = '1'
    $env:CL = '/DNSFWZIP_PORTABLE'
    $probe = 'shell-layout-portable'
    & $env:ComSpec /d /c ('call "' + $vars + '" && cl /nologo /EHsc /utf-8 /Fo:build\'+$probe+'.obj /Fe:build\'+$probe+'.exe tests\shell-layout.cpp shell32.lib user32.lib ole32.lib uuid.lib')
    if ($LASTEXITCODE) { throw 'Shell probe compilation failed' }
    if (!$Faults) {
        python -X utf8 tests/test-batch.py
    } else {
        $work = "$root\build\faults-$([guid]::NewGuid().ToString('N'))"
        New-Item -ItemType Directory -Path $work | Out-Null
        foreach ($folder in 'C','CPP','Asm') {
            Copy-Item "$root\$folder" $work -Recurse
        }
        New-TestCopy portable "$work\app"
        $env:NSFW_APP = "$work\app"
        Write-Host "Isolated test build $work"
        $from="$PWD\CPP\7zip\UI\GUI"
        $to="$work\CPP\7zip\UI\GUI"
        $b=[IO.File]::ReadAllText("$from\Batch.cpp")
        $trace=@'
              {
                wchar_t file[MAX_PATH];
                if (GetEnvironmentVariableW(L"NSFW_TEST_LOG",file,MAX_PATH)) {
                  HANDLE stream=CreateFileW(file,FILE_APPEND_DATA,FILE_SHARE_READ,NULL,OPEN_ALWAYS,0,NULL);
                  DWORD n;
                  WriteFile(stream,dir.c_str(),(DWORD)(dir.size()*2),&n,NULL);
                  WriteFile(stream,L"\n",2,&n,NULL);
                  CloseHandle(stream);
                }
              }
'@
        $b=$b.Replace('ShellExecuteW(NULL,L"open",dir.c_str(),NULL,NULL,SW_SHOWNORMAL);',$trace).Replace('if (!set) return E_NOTIMPL;', 'if (removed==1 && failed.find(L"partial_failure")!=wstring::npos) return E_ACCESSDENIED; if (!set) return E_NOTIMPL;').Replace('  const wstring &path=file.path;','  const wstring &path=file.path; if (path.find(L"no_bin")!=wstring::npos) return E_NOTIMPL;')
        if (!$b.Contains('partial_failure') -or !$b.Contains('no_bin') -or !$b.Contains('NSFW_TEST_LOG')) { throw 'Batch injection failed' }
        $b=$b.Replace('HRESULT hr=s.allowed && !s.group.empty()?', 'HRESULT hr=s.allowed && failed.find(L"hold-back-")==wstring::npos && !s.group.empty()?')
        [IO.File]::WriteAllText("$to\Batch.cpp",$b)
        # Observe the last call only. Never replace the real clipboard, launch folders or play audio in tests.
        $view=[IO.File]::ReadAllText("$from\BatchView.cpp")
        $view=$view.Replace('ShellExecuteW(v.wnd,L"open",dir.c_str(),NULL,NULL,SW_SHOWNORMAL);',$trace)
        $view=$view.Replace('NWindows::ClipboardSetText(v.wnd,text);',('{ const wstring dir(text.Ptr()); '+$trace+' }'))
        $view=$view.Replace('MessageBeep(MB_OK);',('{ const wstring dir(L"sound"); '+$trace+' }'))
        if ($view.Contains('ShellExecuteW(') -or $view.Contains('ClipboardSetText(') -or $view.Contains('MessageBeep(')) { throw 'Unexpected task action' }
        [IO.File]::WriteAllText("$to\BatchView.cpp",$view)
        $f=[IO.File]::ReadAllText("$from\PlannedExtract.cpp").Replace('      Disk now(e.output);','      if (e.output.find(L"full_disk")!=wstring::npos) { SetLastError(ERROR_DISK_FULL); SystemError(e.output); } Disk now(e.output);')
        if (!$f.Contains('full_disk')) { throw 'Disk injection failed' }
        # A separate writer takes the original path just before restoration.
        $restore='    if (!Rename(original,entry.output)) return false;'
        $occupied=@'
    if (entry.output.find(L"final-recovery")!=wstring::npos) {
      HANDLE h=CreateFileW(entry.output.c_str(),GENERIC_WRITE,0,NULL,CREATE_NEW,0,NULL);
      if (h!=INVALID_HANDLE_VALUE) CloseHandle(h);
    }
'@
        if (!$f.Contains($restore)) { throw 'Recovery injection failed' }
        $f=$f.Replace($restore,$occupied+[Environment]::NewLine+$restore)
        [IO.File]::WriteAllText("$to\PlannedExtract.cpp",$f)
        Push-Location $to
        try {
            & $env:ComSpec /d /c ('call "'+$vars+'" && nmake /NOLOGO PLATFORM=x64') *> "$work\fault.log"
            if ($LASTEXITCODE) {
                Get-Content "$work\fault.log" -Tail 8
                throw "Injection build failed"
            }
            Copy-Item x64\NSFW-ZipG.exe "$work\app\NSFW-ZipG.exe" -Force
        } finally {
            Pop-Location
        }
        $env:NSFW_FAULT_ENGINE=(Get-FileHash -LiteralPath "$work\app\NSFW-ZipG.exe").Hash
        python -X utf8 tests/test-batch.py --faults
    }
    if ($LASTEXITCODE) { throw 'Batch tests failed' }
} finally {
    $env:CL = $priorCL
    Pop-Location
}
} finally {
    Exit-TestIsolation $testGuard
}
