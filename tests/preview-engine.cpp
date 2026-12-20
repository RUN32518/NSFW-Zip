// Appended to ImagePreview.cpp in a disposable build only. Exercise the same
// image preparation used by the viewer, without opening a GUI or touching a real archive.
int TestPrepareImages();
int TestPrepareImages()
{
  CAgent *agent=new CAgent;
  CMyComPtr<IInFolderArchive> owner=agent;
  if (owner->Open(NULL,L"sample.7z",L"",NULL,NULL)!=S_OK) return 21;
  Prepare prep;
  prep.arc=&agent->GetArc();
  prep.folder=L"images";
  prep.havePassword=true;
  prep.includeLocked=true;
  prep.password=L"PreviewTest";
  UInt32 count=0;
  if (prep.arc->Archive->GetNumberOfItems(&count)!=S_OK) return 22;
  for (UInt32 i=0;i<count;i++) {
    UString path;
    if (prep.arc->GetItem_Path(i,path)!=S_OK) return 23;
    if (path==L"2.bmp") {
      prep.selected=i;
      if (prep.ProcessVirt()!=S_OK) return 24;
      return prep.first==L"images\\0000000002 - 2.bmp"?0:25;
    }
  }
  return 26;
}
