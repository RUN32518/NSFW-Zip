// Modified by the NSFW-Zip project on 2026-12-17, 2026-12-18.
// Extract.cpp

#include "StdAfx.h"
#ifdef NSFWZIP_PLANNER
#include "../GUI/BatchView.h"
#endif

#include "../../../Common/StringConvert.h"

#include "../../../Windows/FileDir.h"
#include "../../../Windows/FileName.h"
#include "../../../Windows/ErrorMsg.h"
#include "../../../Windows/PropVariant.h"
#include "../../../Windows/PropVariantConv.h"

#include "../Common/ExtractingFilePath.h"
#include "../Common/HashCalc.h"

#include "Extract.h"
#ifdef NSFWZIP_PLANNER
#include "../GUI/PlannedExtract.h"
#include "../GUI/Batch.h"
#include "../FileManager/Desktop.h"
#include "../FileManager/ExtractCallback.h"
#endif
#include "SetProperties.h"

using namespace NWindows;
using namespace NFile;
using namespace NDir;


#ifdef NSFWZIP_PLANNER
namespace {
// A per-task choice temporarily shadows an earlier Apply to all, including
// its ZIP encoding. Restore it even on early exits or a skipped retry.
struct TaskPassword {
  CExtractCallbackImp &callback;
  UString_Wipe previous;
  UInt32 cp;
  bool assigned=false, reuse;
  TaskPassword(CExtractCallbackImp &cb,NBatch::Board *board,unsigned index):
      callback(cb),cp(NDesk::passwordCP),reuse(NDesk::reuse) {
    if (!board) return;
    UString_Wipe value;
    UInt32 encoding;
    if (!board->PasswordFor(index,value,encoding)) return;
    if (reuse) static_cast<UString &>(previous)=cb.Password;
    cb.Password.Wipe_and_Empty();
    cb.Password=value;
    cb.PasswordIsDefined=true;
    NDesk::passwordCP=encoding;
    NDesk::reuse=false;
    assigned=true;
  }
  ~TaskPassword() {
    // A new explicit Apply to all from a correction takes precedence.
    if (!assigned || NDesk::reuse) return;
    callback.Password.Wipe_and_Empty();
    if (reuse) callback.Password=previous;
    callback.PasswordIsDefined=reuse;
    NDesk::reuse=reuse;
    NDesk::passwordCP=cp;
  }
};
}
#endif

static void SetErrorMessage(const char *message,
    const FString &path, HRESULT errorCode,
    UString &s)
{
  s = message;
  s += " : ";
  s += NError::MyFormatMessage(errorCode);
  s += " : ";
  s += fs2us(path);
}


static HRESULT DecompressArchive(
    CCodecs *codecs,
    const CArchiveLink &arcLink,
    UInt64 packSize,
    const NWildcard::CCensorNode &wildcardCensor,
    const CExtractOptions &options,
    bool calcCrc,
    IExtractCallbackUI *callback,
    IFolderArchiveExtractCallback *callbackFAE,
    CArchiveExtractCallback *ecs,
    UString &errorMessage,
    UInt64 &stdInProcessed)
{
  const CArc &arc = arcLink.Arcs.Back();
  stdInProcessed = 0;
  IInArchive *archive = arc.Archive;
  CRecordVector<UInt32> realIndices;
  
  UStringVector removePathParts;

  FString outDir = options.OutputDir;
#ifdef NSFWZIP_PLANNER
  if (options.BesideSource || options.NamedFolder)
  {
    const UString &source=NDesk::archive;
    const int slash=source.ReverseFind_PathSepar()+1;
    if (options.BesideSource) outDir=us2fs(source.Left((unsigned)slash));
    options.OutputBase=fs2us(outDir);
    if (options.NamedFolder)
    {
      UString leaf=source.Ptr((unsigned)slash);
      const int dot=leaf.ReverseFind(L'.');
      if (dot>0) leaf.DeleteFrom((unsigned)dot);
      if (!options.CompoundName.IsEmpty()) leaf=options.CompoundName;
      else if (!arcLink.VolumePaths.IsEmpty())
      {
        const int suffix=leaf.ReverseFind(L'.');
        if (suffix>0)
        {
          const UString ext=leaf.Ptr((unsigned)suffix+1);
          if (ext.IsEqualTo_Ascii_NoCase("7z") || ext.IsEqualTo_Ascii_NoCase("zip") ||
              ext.IsPrefixedBy_Ascii_NoCase("part"))
            leaf.DeleteFrom((unsigned)suffix);
        }
      }
      outDir+=us2fs(Get_Correct_FsFile_Name(leaf));
      NName::NormalizeDirPathPrefix(outDir);
    }
  }
  else
#endif
  if (options.OutDirMode != NExtractOutDirMode::k_Direct)
  {
    UString replaceName = arc.DefaultName;
    if (arcLink.Arcs.Size() > 1)
    {
      // Most "pe" archives have same name of archive subfile "[0]" or ".rsrc_1".
      // So it extracts different archives to one folder.
      // We will use top level archive name
      const CArc &arc0 = arcLink.Arcs[0];
      if (arc0.FormatIndex >= 0 && StringsAreEqualNoCase_Ascii(codecs->Formats[(unsigned)arc0.FormatIndex].Name, "pe"))
        replaceName = arc0.DefaultName;
    }
    const FString correctedName = us2fs(Get_Correct_FsFile_Name(replaceName));
    if (options.OutDirMode == NExtractOutDirMode::k_AddArcName)
    {
      outDir += correctedName;
      NFile::NName::NormalizeDirPathPrefix(outDir);
    }
    else // eo.OutDirMode == NExtractOutDirMode::k_ReplaceAsterisk;
      outDir.Replace(FString("*"), correctedName);
  }

#ifdef NSFWZIP_PLANNER
  options.ActualFolder=fs2us(outDir);
  if (options.OutputBase.IsEmpty()) {
    options.OutputBase=options.ActualFolder;
    if (options.OutputDir.Find(L'*')>=0 || options.OutDirMode==NExtractOutDirMode::k_AddArcName) {
      UString parent=options.OutputBase;
      if (!parent.IsEmpty() && IsPathSepar(parent.Back())) parent.DeleteBack();
      options.OutputBase=parent.Left((unsigned)(parent.ReverseFind_PathSepar()+1));
    }
  }
#endif
  bool elimIsPossible = false;
  UString elimPrefix; // only pure name without dir delimiter
  FString outDirReduced = outDir;
  
  if (options.ElimDup.Val && options.PathMode != NExtract::NPathMode::kAbsPaths)
  {
    UString dirPrefix;
    SplitPathToParts_Smart(fs2us(outDir), dirPrefix, elimPrefix);
    if (!elimPrefix.IsEmpty())
    {
      if (IsPathSepar(elimPrefix.Back()))
        elimPrefix.DeleteBack();
      if (!elimPrefix.IsEmpty())
      {
        outDirReduced = us2fs(dirPrefix);
        elimIsPossible = true;
      }
    }
  }

  const bool allFilesAreAllowed = wildcardCensor.AreAllAllowed();

  if (!options.StdInMode)
  {
    UInt32 numItems;
    RINOK(archive->GetNumberOfItems(&numItems))
    
#ifdef NSFWZIP_PLANNER
    if (options.ActualFolder==options.OutputBase && !options.NamedFolder && (NDesk::batch || NDesk::Read(L"OpenOutput")==1))
      ecs->TrackRoot=options.ActualFolder;
    if (ecs->CompletedItems.Size() != numItems)
    {
      ecs->CompletedItems.Alloc(numItems);
      if (numItems) memset(ecs->CompletedItems, 0, numItems);
    }
#endif
    CReadArcItem item;

    for (UInt32 i = 0; i < numItems; i++)
    {
      if (elimIsPossible
          || !allFilesAreAllowed
          || options.ExcludeDirItems
          || options.ExcludeFileItems)
      {
        RINOK(arc.GetItem(i, item))
        if (item.IsDir ? options.ExcludeDirItems : options.ExcludeFileItems)
          continue;
      }
      else
      {
        #ifdef SUPPORT_ALT_STREAMS
        item.IsAltStream = false;
        if (!options.NtOptions.AltStreams.Val && arc.Ask_AltStream)
        {
          RINOK(Archive_IsItem_AltStream(arc.Archive, i, item.IsAltStream))
        }
        #endif
      }

      #ifdef SUPPORT_ALT_STREAMS
      if (!options.NtOptions.AltStreams.Val && item.IsAltStream)
        continue;
      #endif
      
      if (elimIsPossible)
      {
        const UString &s =
          #ifdef SUPPORT_ALT_STREAMS
            item.MainPath;
          #else
            item.Path;
          #endif
        if (!IsPath1PrefixedByPath2(s, elimPrefix))
          elimIsPossible = false;
        else
        {
          wchar_t c = s[elimPrefix.Len()];
          if (c == 0)
          {
            if (!item.MainIsDir)
              elimIsPossible = false;
          }
          else if (!IsPathSepar(c))
            elimIsPossible = false;
        }
      }

      if (!allFilesAreAllowed)
      {
        if (!CensorNode_CheckPath(wildcardCensor, item))
          continue;
      }

#if 1 // 1 : v24.06 : to exclude AUX items from processing
      if (arc.Ask_Aux)
      {
        bool isAux;
        RINOK(Archive_IsItem_Aux(archive, i, isAux))
        if (isAux)
          continue;
      }
#endif

#ifdef NSFWZIP_PLANNER
      // A password retry reopens the archive. Do not overwrite the files
      // already written by a previous attempt in this task.
      if (ecs->CompletedItems[i]) continue;
#endif
      realIndices.Add(i);
    }
    
    if (realIndices.Size() == 0)
    {
      callback->ThereAreNoFiles();
      return callback->ExtractResult(S_OK);
    }
  }

  if (elimIsPossible)
  {
    removePathParts.Add(elimPrefix);
    // outDir = outDirReduced;
  }

  #ifdef _WIN32
  // GetCorrectFullFsPath doesn't like "..".
  // outDir.TrimRight();
  // outDir = GetCorrectFullFsPath(outDir);
  #endif

  if (outDir.IsEmpty())
    outDir = "." STRING_PATH_SEPARATOR;
  /*
  #ifdef _WIN32
  else if (NName::IsAltPathPrefix(outDir)) {}
  #endif
  */
  else if (!CreateComplexDir(outDir))
  {
    const HRESULT res = GetLastError_noZero_HRESULT();
    SetErrorMessage("Cannot create output directory", outDir, res, errorMessage);
    return res;
  }

  ecs->Init(
      options.NtOptions,
      options.StdInMode ? &wildcardCensor : NULL,
      &arc,
      callbackFAE,
      options.StdOutMode, options.TestMode,
      outDir,
      removePathParts, false,
      packSize);

  ecs->Is_elimPrefix_Mode = elimIsPossible;

  
  #ifdef SUPPORT_LINKS
  
  if (!options.StdInMode &&
      !options.TestMode &&
      options.NtOptions.HardLinks.Val)
  {
    RINOK(ecs->PrepareHardLinks(&realIndices))
  }
    
  #endif

  
  HRESULT result;
  const Int32 testMode = (options.TestMode && !calcCrc) ? 1: 0;

  CArchiveExtractCallback_Closer ecsCloser(ecs);

  if (options.StdInMode)
  {
    result = archive->Extract(NULL, (UInt32)(Int32)-1, testMode, ecs);
    NCOM::CPropVariant prop;
    if (archive->GetArchiveProperty(kpidPhySize, &prop) == S_OK)
      ConvertPropVariantToUInt64(prop, stdInProcessed);
  }
  else
  {
    // v23.02: we reset completed value that could be set by Open() operation
    IArchiveExtractCallback *aec = ecs;
    const UInt64 val = 0;
    RINOK(aec->SetCompleted(&val))
    result = archive->Extract(realIndices.ConstData(), realIndices.Size(), testMode, aec);
  }
  
  const HRESULT res2 = ecsCloser.Close();
  if (result == S_OK)
    result = res2;

  return callback->ExtractResult(result);
}

/* v9.31: BUG was fixed:
   Sorted list for file paths was sorted with case insensitive compare function.
   But FindInSorted function did binary search via case sensitive compare function */

int Find_FileName_InSortedVector(const UStringVector &fileNames, const UString &name);
int Find_FileName_InSortedVector(const UStringVector &fileNames, const UString &name)
{
  unsigned left = 0, right = fileNames.Size();
  while (left != right)
  {
    const unsigned mid = (unsigned)(((size_t)left + (size_t)right) / 2);
    const UString &midVal = fileNames[mid];
    const int comp = CompareFileNames(name, midVal);
    if (comp == 0)
      return (int)mid;
    if (comp < 0)
      right = mid;
    else
      left = mid + 1;
  }
  return -1;
}



HRESULT Extract(
    // DECL_EXTERNAL_CODECS_LOC_VARS
    CCodecs *codecs,
    const CObjectVector<COpenType> &types,
    const CIntVector &excludedFormats,
    UStringVector &arcPaths, UStringVector &arcPathsFull,
    const NWildcard::CCensorNode &wildcardCensor,
    const CExtractOptions &options,
    IOpenCallbackUI *openCallback,
    IExtractCallbackUI *extractCallback,
    IFolderArchiveExtractCallback *faeCallback,
    #ifndef Z7_SFX
    IHashCalc *hash,
    #endif
    UString &errorMessage,
    CDecompressStat &st)
{
  st.Clear();
  UInt64 totalPackSize = 0;
  CRecordVector<UInt64> arcSizes;

  unsigned numArcs = options.StdInMode ? 1 : arcPaths.Size();
#ifdef NSFWZIP_PLANNER
  NBatch::Board *board=static_cast<CExtractCallbackImp *>(extractCallback)->ProgressDialog->Tasks;
#endif

  unsigned i;
  
  for (i = 0; i < numArcs; i++)
  {
    NFind::CFileInfo fi;
    fi.Size = 0;
#ifdef NSFWZIP_PLANNER
    if (board && !board->Included(i)) { arcSizes.Add(0); continue; }
#endif
    if (!options.StdInMode)
    {
      const FString arcPath = us2fs(arcPaths[i]);
#ifdef NSFWZIP_PLANNER
      // Check again per task so a missing input cannot cancel unrelated archives.
      if (!fi.Find_FollowLink(arcPath) || fi.IsDir()) fi.Size=0;
#else
      if (!fi.Find_FollowLink(arcPath))
      {
        const HRESULT errorCode = GetLastError_noZero_HRESULT();
        SetErrorMessage("Cannot find archive file", arcPath, errorCode, errorMessage);
        return errorCode;
      }
      if (fi.IsDir())
      {
        HRESULT errorCode = E_FAIL;
        SetErrorMessage("The item is a directory", arcPath, errorCode, errorMessage);
        return errorCode;
      }
#endif
    }
#ifdef NSFWZIP_PLANNER
    if (board) board->Included(i,&fi.Size);
#endif
    arcSizes.Add(fi.Size);
    totalPackSize += fi.Size;
  }

  CBoolArr skipArcs(numArcs);
  for (i = 0; i < numArcs; i++)
    skipArcs[i] = false;

  CArchiveExtractCallback *ecs = new CArchiveExtractCallback;
  CMyComPtr<IArchiveExtractCallback> ec(ecs);
  
  const bool multi = (numArcs > 1);
  
  ecs->InitForMulti(multi,
      options.PathMode,
      options.OverwriteMode,
      options.ZoneMode,
      false // keepEmptyDirParts
      );
  #ifndef Z7_SFX
  ecs->SetHashMethods(hash);
  #endif

  if (multi)
  {
    RINOK(faeCallback->SetTotal(totalPackSize))
  }

  UInt64 totalPackProcessed = 0;
  bool thereAreNotOpenArcs = false;
#ifdef NSFWZIP_PLANNER
  UString planErrors;
  NBatch::Jobs jobs(arcPathsFull,options);
  unsigned tasks=0;
  CExtractCallbackImp *desktop = static_cast<CExtractCallbackImp *>(extractCallback);
  const UInt32 initialPasswordCP=NDesk::passwordCP;
  NDesk::batch=multi;
  NDesk::allowSkip=!options.StdInMode;
  NDesk::reuse=false;
#endif
  
  for (unsigned pos=0;pos<numArcs;pos++)
  {
#ifdef NSFWZIP_PLANNER
    i=jobs.Index(pos);
#else
    i=pos;
#endif
    if (skipArcs[i])
      continue;
#ifdef NSFWZIP_PLANNER
    if (board && !board->Included(i)) continue;
    // A preceding failed/skipped task can bypass the normal progress update.
    if (board) ecs->LocalProgressSpec->InSize=totalPackProcessed;
    NBatch::Task task(board,i,totalPackProcessed,arcSizes[i],desktop->ProgressDialog->Sync,planErrors);
    if (!jobs.Begin(i,planErrors)) { totalPackProcessed+=arcSizes[i]; continue; }
    ++tasks;
    const UInt32 issues=desktop->IssueCount;
    bool complete=true;
    ecs->Incomplete=false;
    ecs->Inputs=&arcPathsFull;
    ecs->Volumes=NULL;
    ecs->TrackRoot.Empty();
    ecs->SingleFolder.Empty();
    ecs->SingleFile.Empty();
    ecs->ConflictSkipped=false;
    ecs->MultipleOutputs=false;
    NDesk::archive=options.StdInMode?arcPaths[i]:arcPathsFull[i];
    NDesk::zip=NDesk::ZipPath(arcPaths[i]);
    NDesk::detected=0;
    NDesk::retryMessage.Empty();
    if (tasks>1 && !NDesk::reuse)
    {
      desktop->Password.Wipe_and_Empty();
      desktop->PasswordIsDefined=false;
      NDesk::passwordCP=initialPasswordCP;
    }
    TaskPassword taskPassword(*desktop,board,i);
    ecs->CompletedItems.Free();
    const UInt64 beforePackSize=totalPackSize;
retryArchive:
    if (NDesk::retry)
    {
      if (taskPassword.assigned) board->ForgetPassword(i);
      NDesk::reuse=false;
      desktop->Password.Wipe_and_Empty();
      desktop->PasswordIsDefined=false;
      totalPackSize=beforePackSize;
    }
    NDesk::retry=NDesk::skip=false;
    desktop->PasswordWasAsked=false;
#endif

    ecs->InitBeforeNewArchive();

    const UString &arcPath = arcPaths[i];
    NFind::CFileInfo fi;
    if (options.StdInMode)
    {
      // do we need ctime and mtime?
      // fi.ClearBase();
      // fi.Size = 0; // (UInt64)(Int64)-1;
      if (!fi.SetAs_StdInFile())
        return GetLastError_noZero_HRESULT();
    }
    else
    {
      if (!fi.Find_FollowLink(us2fs(arcPath)) || fi.IsDir())
      {
#ifdef NSFWZIP_PLANNER
        jobs.OpenFailed(planErrors);
        totalPackProcessed+=arcSizes[i];
        continue;
#else
        const HRESULT errorCode = GetLastError_noZero_HRESULT();
        SetErrorMessage("Cannot find archive file", us2fs(arcPath), errorCode, errorMessage);
        return errorCode;
#endif
      }
    }

    /*
    #ifndef Z7_NO_CRYPTO
    openCallback->Open_Clear_PasswordWasAsked_Flag();
    #endif
    */

    RINOK(extractCallback->BeforeOpen(arcPath, options.TestMode))
    CArchiveLink arcLink;

    CObjectVector<COpenType> types2 = types;
    /*
    #ifndef Z7_SFX
    if (types.IsEmpty())
    {
      int pos = arcPath.ReverseFind(L'.');
      if (pos >= 0)
      {
        UString s = arcPath.Ptr(pos + 1);
        int index = codecs->FindFormatForExtension(s);
        if (index >= 0 && s.IsEqualTo("001"))
        {
          s = arcPath.Left(pos);
          pos = s.ReverseFind(L'.');
          if (pos >= 0)
          {
            int index2 = codecs->FindFormatForExtension(s.Ptr(pos + 1));
            if (index2 >= 0) // && s.CompareNoCase(L"rar") != 0
            {
              types2.Add(index2);
              types2.Add(index);
            }
          }
        }
      }
    }
    #endif
    */

    COpenOptions op;
    #ifndef Z7_SFX
    op.props = &options.Properties;
    #endif
    op.codecs = codecs;
    op.types = &types2;
    op.excludedFormats = &excludedFormats;
    op.stdInMode = options.StdInMode;
    op.stream = NULL;
    op.filePath = arcPath;

    HRESULT result = arcLink.Open_Strict(op, openCallback);
#ifdef NSFWZIP_PLANNER
    if (NDesk::skip)
    {
      task.skipped=task.passwordSkip=true;
      planErrors+=NDesk::Tr(L"\u5df2\u8df3\u8fc7 ",L"Skipped ");
      planErrors+=arcPath;
      planErrors.Add_LF();
      totalPackProcessed+=fi.Size;
      continue;
    }
    if (result!=S_OK && result!=E_ABORT && desktop->PasswordWasAsked && desktop->PasswordIsDefined
        && !options.StdInMode)
    {
      NDesk::retry=true;
      NDesk::retryMessage=NDesk::Tr(L"\u65e0\u6cd5\u8bfb\u53d6\u52a0\u5bc6\u76ee\u5f55\uff0c\u8bf7\u68c0\u67e5\u5bc6\u7801\u6216\u538b\u7f29\u5305\u3002",L"Cannot open encrypted headers. Check the password or archive.");
      goto retryArchive;
    }
#endif

    if (result == E_ABORT)
      return result;

    // arcLink.Set_ErrorsText();
    RINOK(extractCallback->OpenResult(codecs, arcLink, arcPath, result))

    if (result != S_OK)
    {
#ifdef NSFWZIP_PLANNER
      jobs.OpenFailed(planErrors);
#endif
      thereAreNotOpenArcs = true;
      if (!options.StdInMode)
        totalPackProcessed += fi.Size;
      continue;
    }

   #if defined(_WIN32) && !defined(UNDER_CE) && !defined(Z7_SFX)
    if (options.ZoneMode != NExtract::NZoneIdMode::kNone
        && !options.StdInMode)
    {
      ReadZoneFile_Of_BaseFile(us2fs(arcPath), ecs->ZoneBuf);
    }
   #endif
    

    if (arcLink.Arcs.Size() != 0)
    {
      if (arcLink.GetArc()->IsHashHandler(op))
      {
        if (!options.TestMode)
        {
          /* real Extracting to files is possible.
             But user can think that hash archive contains real files.
             So we block extracting here. */
          // v23.00 : we don't break process.
          RINOK(extractCallback->OpenResult(codecs, arcLink, arcPath, E_NOTIMPL))
          thereAreNotOpenArcs = true;
          if (!options.StdInMode)
            totalPackProcessed += fi.Size;
          continue;
          // return E_NOTIMPL; // before v23
        }
        FString dirPrefix = us2fs(options.HashDir);
        if (dirPrefix.IsEmpty())
        {
          if (!NFile::NDir::GetOnlyDirPrefix(us2fs(arcPath), dirPrefix))
          {
            // return GetLastError_noZero_HRESULT();
          }
        }
        if (!dirPrefix.IsEmpty())
          NName::NormalizeDirPathPrefix(dirPrefix);
        ecs->DirPathPrefix_for_HashFiles = dirPrefix;
      }
    }

    if (!options.StdInMode)
    {
      // numVolumes += arcLink.VolumePaths.Size();
      // arcLink.VolumesSize;

      // totalPackSize -= DeleteUsedFileNamesFromList(arcLink, i + 1, arcPaths, arcPathsFull, &arcSizes);
      // numArcs = arcPaths.Size();
      if (arcLink.VolumePaths.Size() != 0)
      {
        Int64 correctionSize = (Int64)arcLink.VolumesSize;
        FOR_VECTOR (v, arcLink.VolumePaths)
        {
          int index = Find_FileName_InSortedVector(arcPathsFull, arcLink.VolumePaths[v]);
          if (index >= 0)
          {
            if (
#ifdef NSFWZIP_PLANNER
                (unsigned)index != i
#else
                (unsigned)index > i
#endif
                )
            {
              skipArcs[(unsigned)index] = true;
#ifdef NSFWZIP_PLANNER
              if (board) board->Merge((unsigned)index);
#endif
              correctionSize -= arcSizes[(unsigned)index];
            }
          }
        }
        if (correctionSize != 0)
        {
          Int64 newPackSize = (Int64)totalPackSize + correctionSize;
          if (newPackSize < 0)
            newPackSize = 0;
          totalPackSize = (UInt64)newPackSize;
          RINOK(faeCallback->SetTotal(totalPackSize))
        }
      }
    }

    /*
    // Now openCallback and extractCallback use same object. So we don't need to send password.

    #ifndef Z7_NO_CRYPTO
    bool passwordIsDefined;
    UString password;
    RINOK(openCallback->Open_GetPasswordIfAny(passwordIsDefined, password))
    if (passwordIsDefined)
    {
      RINOK(extractCallback->SetPassword(password))
    }
    #endif
    */

    CArc &arc = arcLink.Arcs.Back();
    arc.MTime.Def = !options.StdInMode
        #ifdef _WIN32
        && !fi.IsDevice
        #endif
        ;
    if (arc.MTime.Def)
      arc.MTime.Set_From_FiTime(fi.MTime);

    UInt64 packProcessed = 0;
    const bool calcCrc =
        #ifndef Z7_SFX
          (hash != NULL);
        #else
          false;
        #endif

#ifdef NSFWZIP_PLANNER
    if (board) board->Start(i,totalPackProcessed,fi.Size+arcLink.VolumesSize);
    jobs.Volumes(arcLink);
    ecs->Volumes=&arcLink.VolumePaths;
    CArchiveLink inner;
    UString detail;
    const HRESULT expanded=jobs.Expand(arcLink,inner,op,openCallback,faeCallback,ecs,detail);
    if (expanded!=S_OK) {
      if (expanded==E_ABORT || expanded==E_OUTOFMEMORY) return expanded;
      planErrors+=arcPath;
      planErrors.Add_LF();
      planErrors+=detail.IsEmpty()?NError::MyFormatMessage(expanded):detail;
      planErrors.Add_LF();
      totalPackProcessed+=fi.Size+arcLink.VolumesSize;
      continue;
    }
    const CArchiveLink &payload=inner.Arcs.IsEmpty()?arcLink:inner;
    ecs->Compare.codecs=codecs;
    ecs->Compare.archive=inner.Arcs.IsEmpty()?arcPathsFull[i]:inner.Arcs.Front().Path;
    ecs->Compare.password=desktop->PasswordIsDefined ? &desktop->Password : NULL;
    desktop->Compare=&ecs->Compare;
    if (options.PlanMode != NPlan::Ordinary)
    {
      const HRESULT planned = NPlan::ExtractPlanned(payload, arcPathsFull[i], arcPathsFull, options,
          fi.Size + arcLink.VolumesSize, faeCallback, ecs, detail, *desktop->ProgressDialog, task.output);
      if (planned == HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION) && NDesk::zip && desktop->PasswordWasAsked)
      {
        NDesk::retry = true;
        NDesk::retryMessage = NError::MyFormatMessage(planned);
      }
      if (NDesk::retry) goto retryArchive;
      if (NDesk::skip)
      {
        task.skipped=task.passwordSkip=true;
        planErrors+=NDesk::Tr(L"\u5df2\u8df3\u8fc7 ",L"Skipped ");
        planErrors+=arcPath;
        planErrors.Add_LF();
        totalPackProcessed+=fi.Size+arcLink.VolumesSize;
        continue;
      }
      if (planned == E_ABORT || planned == E_OUTOFMEMORY)
        return planned;
      if (planned != S_OK)
      {
        complete=false;
        if (!planErrors.IsEmpty())
          planErrors.Add_LF();
        if (multi)
        {
          planErrors += arcPathsFull[i];
          planErrors.Add_LF();
        }
        planErrors += detail;
      }
    }
    else
#endif
    {
      const HRESULT ordinaryResult=DecompressArchive(
          codecs,
#ifdef NSFWZIP_PLANNER
          payload,
#else
          arcLink,
#endif
          fi.Size + arcLink.VolumesSize,
          wildcardCensor,
          options,
          calcCrc,
          extractCallback, faeCallback, ecs,
          errorMessage, packProcessed);
#ifdef NSFWZIP_PLANNER
      if (NDesk::retry) goto retryArchive;
      if (NDesk::skip)
      {
        task.skipped=task.passwordSkip=true;
        planErrors+=NDesk::Tr(L"\u5df2\u8df3\u8fc7 ",L"Skipped ");
        planErrors+=arcPath;
        planErrors.Add_LF();
        totalPackProcessed+=fi.Size+arcLink.VolumesSize;
        continue;
      }
      if (!ecs->MultipleOutputs && !ecs->SingleFolder.IsEmpty()) options.ActualFolder=ecs->SingleFolder;
      if (ordinaryResult==E_ABORT || ordinaryResult==E_OUTOFMEMORY) return ordinaryResult;
      if (ordinaryResult!=S_OK) {
        ecs->ConflictSkipped=false;
        complete=false;
        planErrors+=arcPath; planErrors.Add_LF();
        planErrors+=errorMessage.IsEmpty()?NError::MyFormatMessage(ordinaryResult):errorMessage;
        errorMessage.Empty();planErrors.Add_LF();
      }
      if (options.DeleteSource) {
        if (!wildcardCensor.AreAllAllowed() || options.StdInMode || options.StdOutMode || options.TestMode ||
            options.ExcludeDirItems || options.ExcludeFileItems || !ecs->CompletedItems.Size()) complete=false;
        for (size_t k=0;k<ecs->CompletedItems.Size();++k)
          if (!ecs->CompletedItems[k]) { complete=false; break; }
      }
#else
      RINOK(ordinaryResult)
#endif
    }
#ifdef NSFWZIP_PLANNER
    if (options.DeleteSource) {
      if (!inner.Arcs.IsEmpty() && inner.Close()!=S_OK) complete=false;
      inner.Release();
      if (arcLink.Close()!=S_OK) complete=false;
      arcLink.Release();
      RINOK(faeCallback->SetCompleted(&totalPackProcessed))
    }
    task.ok=complete && !ecs->Incomplete && desktop->IssueCount==issues;
    if (!task.ok && ecs->ConflictSkipped && desktop->IssueCount==issues)
      task.skipped=true;
    if (board && task.ok) {
      if (options.PlanMode==NPlan::Ordinary && !ecs->MultipleOutputs)
        options.ActualFile=ecs->SingleFile;
      task.singleFile=!options.ActualFile.IsEmpty();
      task.output=task.singleFile ? options.ActualFile : options.ActualFolder;
    }
    task.retained=!jobs.Finish(task.ok,planErrors);
#endif

    if (!options.StdInMode)
      packProcessed = fi.Size + arcLink.VolumesSize;
    totalPackProcessed += packProcessed;
    ecs->LocalProgressSpec->InSize += packProcessed;
    ecs->LocalProgressSpec->OutSize = ecs->UnpackSize;
    if (!errorMessage.IsEmpty())
      return E_FAIL;
  }

  if (multi || thereAreNotOpenArcs)
  {
    RINOK(faeCallback->SetTotal(totalPackSize))
    RINOK(faeCallback->SetCompleted(&totalPackProcessed))
  }

  st.NumFolders = ecs->NumFolders;
  st.NumFiles = ecs->NumFiles;
  st.NumAltStreams = ecs->NumAltStreams;
  st.UnpackSize = ecs->UnpackSize;
  st.AltStreams_UnpackSize = ecs->AltStreams_UnpackSize;
#ifdef NSFWZIP_PLANNER
  st.NumArchives = tasks;
#else
  st.NumArchives = arcPaths.Size();
#endif
  st.PackSize = ecs->LocalProgressSpec->InSize;
#ifdef NSFWZIP_PLANNER
  jobs.Report(planErrors);
  if (!planErrors.IsEmpty())
  {
    errorMessage = planErrors;
    return E_FAIL;
  }
#endif
  return S_OK;
}
