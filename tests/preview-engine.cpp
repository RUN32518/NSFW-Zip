// Appended to ImagePreview.cpp in a disposable build only. Exercise the same
// image preparation used by the viewer with synthetic archives.
#ifdef PREVIEW_VIEWER_STUB
#include <windows.h>
#include <wchar.h>
int wmain(int argc,wchar_t **argv)
{
  // Keep the test viewer alive long enough to observe the preview session.
  // A quick exit is intentionally handled as a single-instance handoff.
  const wchar_t *leaf=argc==2?wcsrchr(argv[1],L'\\'):NULL;
  if (leaf && !wcscmp(leaf+1,L"0000000001 - 1.bmp")) {
    Sleep(3000);
    return 0;
  }
  if (leaf && !wcscmp(leaf+1,L"0000000002 - 2.bmp")) return 0;
  // Direct opening accepts only the archive and selected member.
  return argc==2 && (!wcscmp(argv[1],L"sample.7z|2.bmp") ||
                     !wcscmp(argv[1],L"sample.zip|2.bmp")) ? 0 : 1;
}
#else
static int CheckDirectOpen(IInFolderArchive *agent,const wchar_t *source)
{
  if (!HoneyviewTarget(source,L"../bad.bmp").IsEmpty() ||
      !HoneyviewTarget(source,L"bad|file.bmp").IsEmpty() ||
      !HoneyviewTarget(L"nested.zipx",L"2.bmp").IsEmpty() ||
      HoneyviewTarget(L"sample.zip",L"nested/2.bmp")!=L"sample.zip|nested\\2.bmp")
    return 31;
  wchar_t viewer[MAX_PATH];
  const DWORD n=GetFullPathNameW(L"Honeyview.exe",MAX_PATH,viewer,NULL);
  if (!n || n>=MAX_PATH || !NDesk::IsHoneyview(viewer) ||
      !NDesk::SaveViewerPath(viewer) || !NDesk::Save(L"UseHoneyview",1) ||
      ResolveHoneyview()!=viewer) return 32;
  CMyComPtr<IFolderFolder> folder;
  UInt32 count=0;
  if (agent->BindToRootFolder(&folder)!=S_OK || folder->LoadItems()!=S_OK ||
      folder->GetNumberOfItems(&count)!=S_OK) return 33;
  for (UInt32 i=0;i<count;i++) {
    NWindows::NCOM::CPropVariant name;
    if (folder->GetProperty(i,kpidName,&name)!=S_OK) return 34;
    if (name.vt!=VT_BSTR || wcscmp(name.bstrVal,L"2.bmp")) continue;
    for (unsigned known=0;known<2;known++) {
      CFolderLink link;
      link.FilePath=source;
      link.UsePassword=known!=0;
      if (known) link.Password=L"PreviewTest";
      CImagePreview preview;
      CProcess process;
      if (!preview.Open(NULL,folder,i,L"2.bmp",link,true,process) ||
          !preview.selected.IsEmpty() || !preview.directory.GetPath().IsEmpty()) return 35;
      DWORD status=1;
      if (WaitForSingleObject(process,5000)!=WAIT_OBJECT_0 ||
          !process.GetExitCodeProcess(&status) || status) return 36;
    }
    return 0;
  }
  return 37;
}

int TestPrepareImages();
int TestPrepareImages()
{
  CAgent *agent=new CAgent;
  CMyComPtr<IInFolderArchive> owner=agent;
  const wchar_t *source=GetFileAttributesW(L"sample.zip")!=INVALID_FILE_ATTRIBUTES ? L"sample.zip" : L"sample.7z";
  if (owner->Open(NULL,source,L"",NULL,NULL)!=S_OK) return 21;
  const int direct=CheckDirectOpen(agent,source);
  if (direct) return direct;
  ImageScan scan;
  scan.arc=&agent->GetArc();
  scan.havePassword=true;
  UInt32 count=0;
  if (scan.arc->Archive->GetNumberOfItems(&count)!=S_OK) return 22;
  for (UInt32 i=0;i<count;i++) {
    UString path;
    if (scan.arc->GetItem_Path(i,path)!=S_OK) return 23;
    if (path==L"2.bmp") {
      scan.selected=i;
      if (scan.ProcessVirt()!=S_OK) return 27;
      Prepare prep(scan);
      prep.folder=L"images";
      prep.password=L"PreviewTest";
      if (prep.ProcessVirt()!=S_OK) return 24;
      return prep.first==L"images\\0000000002 - 2.bmp"?0:25;
    }
  }
  return 26;
}
#endif
