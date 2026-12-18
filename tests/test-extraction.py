"""Windows integration tests. Only synthetic archives, isolated output and this test's own windows."""
import ctypes as c
import hashlib
import io
import json
import os
import platform
import struct
import subprocess
import sys
import tarfile
import tempfile
import time
import warnings
import winreg
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
APP = Path(os.environ.get("NSFW_APP", ROOT / "dist/NSFW-Zip-x64"))
OUT = Path(tempfile.mkdtemp(prefix="plan-",dir=ROOT / "build"))
# In isolated runs exercise the shipping portable binaries with a fresh hive.
# Do not share menu, deletion or password settings with a running desktop copy.
isolated = os.environ.get("NSFW_TEST_PORTABLE")=="1"
if isolated:
    import shutil
    base=ROOT/"dist/NSFW-Zip-x64-Portable"
    if APP == ROOT/"dist/NSFW-Zip-x64":
        APP=base
    if (APP/"NSFW-Zip.exe").read_bytes()!=(base/"NSFW-Zip.exe").read_bytes():
        raise RuntimeError("Expected portable build")
    APP=Path(shutil.copytree(APP, OUT/"app", ignore=shutil.ignore_patterns("Config")))
    config=APP/"Config"
    config.mkdir()
    test_hive=c.c_void_p()
    rc=c.windll.advapi32.RegLoadAppKeyW(str(config/"Settings.dat"),c.byref(test_hive),winreg.KEY_ALL_ACCESS,0,0)
    if rc: raise c.WinError(rc)
def profile_key():
    return winreg.CreateKey(test_hive.value if isolated else winreg.HKEY_CURRENT_USER,r"Software\NSFW-Zip")

MODES = ["--smart","--rename","--rename-collapse","--rename-merge","--rename-all"]
print("Test output", OUT, flush=True)
user = c.WinDLL("user32")
enum = c.WINFUNCTYPE(c.c_int,c.c_void_p,c.c_void_p)
send = user.SendMessageW
send.argtypes = [c.c_void_p,c.c_uint,c.c_size_t,c.c_void_p]
send.restype = c.c_ssize_t
get = user.GetDlgItem
get.restype = c.c_void_p
get.argtypes = [c.c_void_p,c.c_int]
user.GetWindowThreadProcessId.argtypes = [c.c_void_p,c.POINTER(c.c_ulong)]
def label(w):
    b = c.create_unicode_buffer(2048)
    send(w,13,len(b),b)
    return b.value

def windows(pid):
    result = []
    @enum
    def collect(w,_):
        owner = c.c_ulong()
        user.GetWindowThreadProcessId(w,c.byref(owner))
        if pid == owner.value and user.IsWindowVisible(w):
            result.append(w)
        return 1
    user.EnumWindows(collect,0)
    return result

def drive(args,actions):
    p = subprocess.Popen(list(map(str,args)),cwd=OUT)
    end = time.monotonic()+12
    seen = []
    last = None
    try:
        while p.poll() is None:
            if time.monotonic()>end:
                raise TimeoutError((args,seen))
            time.sleep(.04)
            for w in windows(p.pid):
                if w == last:
                    continue
                title = label(w)
                if get(w,6241):
                    path = label(get(w,6241))
                    if not actions:
                        raise AssertionError(("unexpected conflict",path))
                    action,scope,*manual = actions.pop(0)
                    seen.append([title,path,label(get(w,6242)),label(get(w,6249)),action,scope])
                    send(get(w,6243),0x14e,scope,None)
                    if manual: send(get(w,6248),12,0,c.c_wchar_p(manual[0]))
                    cmd = {"replace":6244,"auto":6246,"skip":6245,"cancel":2,"manual":6247}[action]
                    if cmd==6244: assert user.IsWindowVisible(get(w,6244))
                    user.PostMessageW(w,0x111,cmd,0)
                elif get(w,104) and get(w,130) and get(w,3430):
                    action,mode,dest = actions.pop(0)
                    assert action=="dialog"
                    box = get(w,104)
                    assert send(box,0x147,0,None)==0 and send(box,0x146,0,None)==6
                    send(box,0x14e,mode,None)
                    send(w,0x111,104+65536,box)
                    assert bool(user.IsWindowEnabled(get(w,102))) == (mode==0)
                    assert bool(user.IsWindowEnabled(get(w,3430))) == (mode==0)
                    send(get(w,100),0x14e,c.c_size_t(-1).value,None)
                    send(get(w,100),12,0,c.c_wchar_p(str(dest)))
                    seen.append([title,"mode",mode])
                    user.PostMessageW(w,0x111,1,0)
                elif get(w,65535) and (get(w,1) or get(w,2)) and get(w,20):
                    texts=[]
                    @enum
                    def child(hwnd,_):
                        texts.append(label(hwnd))
                        return 1
                    user.EnumChildWindows(w,child,0)
                    seen.append([title,*texts])
                    user.PostMessageW(w,0x111,1 if get(w,1) else 2,0)
                elif get(w,2) and any(k in label(get(w,2)) for k in ("Close","关闭")):
                    seen.append([title,"completion"])
                    user.PostMessageW(w,16,0,0)
                else:
                    continue
                last = w
        assert not actions, ("unused actions",actions,seen)
        return p.returncode,seen
    finally:
        if p.poll() is None:
            p.kill()
            p.wait()

def digest(blob):
    return hashlib.sha256(blob).hexdigest()

def tree(root):
    return {p.relative_to(root).as_posix()+("/" if p.is_dir() else ""):
        None if p.is_dir() else digest(p.read_bytes()) for p in root.rglob("*")}

def writezip(path, entries):
    with warnings.catch_warnings():
        warnings.filterwarnings("ignore",message="Duplicate name")
        with zipfile.ZipFile(path,"w",zipfile.ZIP_DEFLATED) as z:
            for name,blob in entries:
                z.writestr(name,blob if blob is not None else b"")

def expected_tree(expected):
    result={}
    for name,blob in expected.items():
        result[name]=None if blob is None else digest(blob if isinstance(blob,bytes) else blob.encode())
        for part in Path(name).parents:
            if str(part)!=".": result[part.as_posix()+"/"]=None
    return result

records=[]
def test(case,mode,entries,expected,*,name="作品.zip",existing=None,actions=(),fail=False,build=writezip,dialog=False,beside=False):
    path=OUT/("%03d-%s-%s"%(len(records),case,mode))
    path.mkdir()
    source=path/name
    inputs=list(entries.items()) if isinstance(entries,dict) else entries
    build(source,inputs)
    src=digest(source.read_bytes())
    dest=path if beside else path/"out"
    dest.mkdir(exist_ok=True)
    for n,value in (existing or {}).items():
        f=dest/n
        f.parent.mkdir(parents=True,exist_ok=True)
        if value is None: f.mkdir(exist_ok=True)
        else: f.write_text(value,encoding="utf-8")
    before=tree(dest)
    act=list(actions)
    start=time.monotonic()
    if dialog:
        args=[APP/"NSFW-ZipG.exe","x","-ad","-o"+str(path/"作品"),source]
        act.insert(0,("dialog",mode+1,dest))
    else:
        args=[APP/("NSFW-ZipG.exe" if (actions or fail) else "NSFW-Zip.exe"),MODES[mode],source]
        if not beside: args+=["--output",dest]
    print(path.name,end=" ",flush=True)
    code,shown=drive(args,act)
    actual=tree(dest)
    target=expected_tree(expected)
    if beside: target[source.name]=src
    assert digest(source.read_bytes())==src
    assert bool(code)==fail, (code,shown,actual)
    assert actual==target,(actual,target,shown)
    if fail and code!=255: assert shown, ("no error dialog",code)
    records.append(dict(case=case,mode=MODES[mode],source=name,sourceSHA256=src,before=before,
        builder=build.__name__,inputs=[n for n,_ in inputs],expectedFiles=sum(v is not None for v in target.values()),
        status="PASS",expectedFailure=fail,
        expected=target,actual=actual,dialogs=shown,exitCode=code,seconds=round(time.monotonic()-start,3)))
    print("PASS",flush=True)

def structural():
    six={"原目录/内容/"+p:str(i) for i,p in enumerate(["A/01.jpg","A/02.jpg","B/01.jpg","B/02.jpg","A/C/01.jpg","B/D/01.jpg"])}
    for i in range(5):
        test("T01",i,{"001.jpg":"1"},{"001.jpg":"1"},beside=True)
        test("T02",i,{"ABC/DEF/001.jpg":"x"},{["ABC/DEF/001.jpg","作品/DEF/001.jpg","作品/001.jpg","作品/001.jpg","作品/作品 (1)/001.jpg"][i]:"x"})
        target=[six,{k.replace("原目录","001"):v for k,v in six.items()},
            {k.replace("原目录/内容","001"):v for k,v in six.items()},
            {"001/"+p:str(n) for n,p in enumerate(["01.jpg","02.jpg","01 (1).jpg","02 (1).jpg","01 (2).jpg","01 (3).jpg"])},
            {"001/001 (1)/"+p:str(n) for n,p in enumerate(["001 (2)/01.jpg","001 (2)/02.jpg","001 (3)/01.jpg","001 (3)/02.jpg","001 (2)/001 (4)/01.jpg","001 (3)/001 (5)/01.jpg"])}][i]
        test("T03",i,list(reversed(six.items())),target,name="001.zip")
    test("T04",2,{"ABC/DEF/说明.txt":"s","ABC/DEF/GHI/001.jpg":"x"},{"作品/说明.txt":"s","作品/GHI/001.jpg":"x"})
    siblings={"第一章/图片/原图/01.jpg":"a","第二章/图片/原图/02.jpg":"b"}
    test("T05",2,{"ABC/"+k:v for k,v in siblings.items()},{"作品/"+k:v for k,v in siblings.items()})
    for i in range(1,5):
        empty={"A/B/":None,"C/":None}
        test("T06",i,empty,empty)
        mix={"A/":None,"B/":None,"001.jpg":"x"}
        target={"作品/001.jpg":"x"}
        if i!=3:
            for j,n in enumerate(["A","B"],1): target["作品/"+(f"作品 ({j})" if i==4 else n)+"/"]=None
        test("T07",i,mix,target)
    test("T08",1,{"a":"","b":""},{"作品/a":"","作品/b":""})
    test("T08-explicit",1,{"ABC/":None,"ABC/DEF/":None,"ABC/DEF/001.jpg":"x"},{"作品/DEF/001.jpg":"x"})

def filtering(key):
    meta={"__MACOSX/f":"a",".DS_Store":"b","THUMBS.DB":"c","trash/ehthumbs.db":"d","e/ehthumbs_vista.db":"e","desktop.ini":"f","ABC/001.jpg":"g"}
    target={"作品/"+k:v for k,v in meta.items()}
    test("T09",1,meta,{"作品/001.jpg":"g"})
    test("T09-smart",0,meta,target)
    winreg.SetValueEx(key,"CleanMetadata",0,winreg.REG_DWORD,0)
    try: test("T09-off",1,meta,target)
    finally: winreg.SetValueEx(key,"CleanMetadata",0,winreg.REG_DWORD,1)
    test("T10",2,{"a/Thumbs.db":"j","001":"a"},{"001":"a"})
    test("T10-empty",2,{"a/.DS_Store":"j","__MACOSX/q":"c"},{},fail=True)
    ad=struct.pack(">II16sHIII",0x51607,0x20000,b"Mac OS X",1,9,38,32)+bytes(32)
    good={"._普通文件":"t","._bad":ad[:-4],"desktop.ini.txt":"f","MyThumbs.db":"h",".hidden":"v"}
    test("T11",1,{**good,"._apple":ad,"Thumbs.db":"remove"},{"Thumbs.db":"keep",**{"作品/"+k:v for k,v in good.items()}},existing={"Thumbs.db":"keep"})

def sorting():
    test("T12",3,{"C/001 (1).jpg":"c","B/001.jpg":"b","A/001.jpg":"a"},{"作品/001.jpg":"a","作品/001 (1).jpg":"c","作品/001 (2).jpg":"b"})
    for i in range(1,5):
        test("T13",i,[("A/same","1"),("A/same","2"),("A/same","3")],{"作品/same":"1","作品/same (1)":"2","作品/same (2)":"3"})
    test("T14",4,{"B/D/x":"D","A/Z/x":"Z","B/C/x":"C","A/Y/x":"Y"},
        {f"作品/作品 ({i})/作品 ({j})/x":n for i,j,n in [(1,3,"Y"),(1,4,"Z"),(2,5,"C"),(2,6,"D")]})
    test("T14-numeric",4,{"10/x":"10","2/x":"2"},{"作品/作品 (1)/x":"2","作品/作品 (2)/x":"10"})
    test("T15",4,{"001 (1)":"f","A/":None,"B/":None},{"001/001 (1)":"f","001/001 (2)/":None,"001/001 (3)/":None},name="001.zip")


def conflicts():
    entries={"A/B/page":"x"}
    old={"作品/keep":"preserve"}
    test("T16-auto",4,entries,{**old,"作品 (1)/作品 (2)/page":"x"},existing=old,actions=[("auto",0)])
    test("T16-manual",4,entries,{**old,"作品 高清版/作品 高清版 (1)/page":"x"},existing=old,actions=[("manual",0,"作品 高清版")])
    test("T16-merge",4,entries,{**old,"作品/作品 (1)/page":"x"},existing=old,actions=[("replace",0)])
    test("T16-check",4,entries,{**old,"other/keep":"data","other (1)/other (2)/page":"x"},
        existing={**old,"other/keep":"data"},actions=[("manual",0,"other"),("auto",0)])
    test("T17-overwrite",0,{"x":"new"},{"x":"new"},existing={"x":"old"},actions=[("replace",0)])
    test("T17-skip",0,{"x":"new"},{"x":"old"},existing={"x":"old"},actions=[("skip",0)],fail=True)
    test("T17-cancel",0,{"x":"new"},{"x":"old"},existing={"x":"old"},actions=[("cancel",0)],fail=True)
    test("T17-reserve",3,{"A/s.txt":"1","B/s.txt":"2"},{"作品/s.txt":"0","作品/s (1).txt":"2","作品/s (2).txt":"1"},
        existing={"作品/s.txt":"0"},actions=[("replace",1),("auto",0)])
    for scope in (0,1,2):
        entries={"A/a":"1","A/b":"2","B/c":"3"}
        disk={"作品/"+k:"old" for k in entries}
        target={**disk,**{"作品/"+k+" (1)":v for k,v in entries.items()}}
        actions=[("replace",scope),("auto",scope)] if scope else [
            ("replace",0),("replace",0),("replace",0),("auto",0),("auto",0),("auto",0)]
        test("T17-scope"+str(scope),0,entries,target,existing=disk,actions=actions)

def safety():
    test("T18-type",0,{"a/x":"x"},{"a":"file","a (1)/x":"x"},existing={"a":"file"},actions=[("auto",0)])
    test("T18-type",0,{"a":"file"},{"a/":None,"b":"file"},existing={"a/":None},actions=[("manual",0,"b")])
    for n,path in enumerate(["../escape","A/../../bad","/absolute","C:/root","a:stream","A/CON.txt","aux","a. ","bad?name","A/"+"x"*240]):
        test("T18-unsafe"+str(n),1,{"ok":"safe",path:"bad"},{},fail=True)
    test("T18-source",0,{"作品.zip":"no"},{},beside=True,fail=True)
    test("T18-case",3,{"A/x.txt":"a","B/X.txt":"b"},{"作品/x.txt":"a","作品/X (1).txt":"b"})
    def link(path,_):
        with zipfile.ZipFile(path,"w") as z:
            x=zipfile.ZipInfo("unsafe")
            x.create_system=3
            x.external_attr=0o120777 << 16
            z.writestr(x,"../outside")
    test("T18-link",0,{}, {},fail=True,build=link)
    def tarlink(path,_):
        with tarfile.open(path,"w") as z:
            x=tarfile.TarInfo("escape")
            x.type=tarfile.SYMTYPE
            x.linkname="../outside"
            z.addfile(x)
    test("T18-tar-link",1,{}, {},name="作品.tar",fail=True,build=tarlink)
    assert not list(OUT.rglob("escape"))
    assert not list(OUT.rglob("bad"))

def extra():
    test("base",1,{"A/x":"x"},{"作品.part1/x":"x"},name="作品.part1.zip")
    test("base",1,{"A/x":"x"},{"作品.Vol.01/x":"x"},name="作品.Vol.01.zip")
    test("flat-numeric",3,{"10/p":"10","2/p":"2","p":"0"},{"作品/p":"0","作品/p (1)":"2","作品/p (2)":"10"})
    def write7z(path,entries):
        data=path.parent/"input"
        data.mkdir()
        for name,blob in entries:
            f=data/name
            f.parent.mkdir(parents=True,exist_ok=True)
            f.write_text(blob,encoding="utf-8")
        subprocess.run([APP/"7z.exe","a",path,"."],cwd=data,check=True,stdout=subprocess.DEVNULL)
    test("solid",3,{"A/x":"a","B/x":"b"},{"作品.v1.2.3/x":"a","作品.v1.2.3/x (1)":"b"},name="作品.v1.2.3.7z",build=write7z)
    test("solid-probe",3,{"A/._note":"real","B/x":"b"},{"作品/._note":"real","作品/x":"b"},name="作品.7z",build=write7z)
    for mode in range(5):
        before=len(records)
        target=["ABC/DEF/001.jpg","作品/DEF/001.jpg","作品/001.jpg","作品/001.jpg","作品/作品 (1)/001.jpg"][mode]
        test("dialog",mode,{"ABC/DEF/001.jpg":"x"},{target:"x"},dialog=True)
        test("7z",mode,{"ABC/DEF/001.jpg":"x"},{target:"x"},name="作品.7z",build=write7z)
        assert records[before]["actual"]==records[-1]["actual"]
    def writetar(path,entries):
        with tarfile.open(path,"w") as z:
            for name,text in entries:
                item=tarfile.TarInfo(name)
                raw=text.encode()
                item.size=len(raw)
                z.addfile(item,io.BytesIO(raw))
    test("tar",1,{"A/B/x":"ok"},{"作品/B/x":"ok"},name="作品.tar",build=writetar)
    test("empty-content",3,{"A/.DS_Store":"x"},{},fail=True)
    test("case-fold",1,{"A/x":"one","a/y":"two"},{"作品/A/x":"one","作品/a (1)/y":"two"})
    test("T13-repeat",3,[("A/same","1"),("A/same","2"),("A/same","3")],
        {"作品/same":"1","作品/same (1)":"2","作品/same (2)":"3"})
    assert records[-1]["actual"]==next(r["actual"] for r in records if r["case"]=="T13" and r["mode"]=="--rename-merge")

def batch():
    path=OUT/"batch"
    path.mkdir()
    sources=[]
    for name in ["one","two"]:
        src=path/name/"作品.zip"
        src.parent.mkdir()
        writezip(src,[("A/x",name)])
        sources.append(src)
    for scope in (0,1,2):
        for src in sources:
            existing=src.parent/"作品"
            existing.mkdir(exist_ok=True)
            (existing/"x").write_bytes(b"old")
        actions=[("replace",scope),("replace",scope)]*(1 if scope==2 else 2)
        code,shown=drive([APP/"NSFW-ZipG.exe","--rename",*sources],actions)
        assert code==0 and all((s.parent/"作品/x").read_text()==s.parent.name for s in sources),shown
        records.append(dict(case="T17-batch"+str(scope),dialogs=shown,actual=tree(path),exitCode=code))
    print("Batch scopes PASS")

def failure_paths():
    def corrupt(p,es):
        with zipfile.ZipFile(p,'w',zipfile.ZIP_STORED) as z:
            z.writestr('x','good')
            z.writestr('y','BADCRC')
        p.write_bytes(p.read_bytes().replace(b'BADCRC',b'XXXXXX'))
    test("crc",1,{}, {"作品/x":"old"},fail=True,build=corrupt,
        existing={"作品/x":"old"},actions=[("replace",0),("replace",0)])
    assert any("校验" in str(t) or "validation" in str(t) for t in records[-1]["dialogs"])
    import _winapi
    path=OUT/"junction"
    outside=path/"outside"
    outside.mkdir(parents=True)
    (outside/"x").write_bytes(b"safe")
    dest=path/"to"
    dest.mkdir()
    archive=path/"test.zip"
    writezip(archive,[("A/x","bad")])
    link=dest/"A"
    _winapi.CreateJunction(str(outside),str(link))
    before=digest(archive.read_bytes())
    try:
        code,shown=drive([APP/"NSFW-ZipG.exe","--smart",archive,"--output",dest],[])
        assert code!=0 and (outside/"x").read_bytes()==b"safe" and before==digest(archive.read_bytes())
        assert any("重解析点" in str(t) or "reparse" in str(t) for t in shown)
        records.append(dict(case="T18-junction",dialogs=shown,sourceSHA256=before,exitCode=code))
    finally:
        if link.is_junction() and link.resolve()==outside.resolve():
            link.rmdir()
    print("Junction PASS")
    # A skipped file in an earlier task must not stop the next one.
    first=path/"A.zip"
    last=path/"B.zip"
    writezip(first,[("first.txt","incoming")])
    writezip(last,[("last.txt","last")])
    (dest/"first.txt").write_bytes(b"existing")
    code,shown=drive([APP/"NSFW-ZipG.exe","--smart",first,last,"--output",dest],[("skip",0)])
    assert code!=0 and (dest/"first.txt").read_bytes()==b"existing" and (dest/"last.txt").read_bytes()==b"last"
    records.append(dict(case="T17-batch-skip",dialogs=shown,actual=tree(dest),exitCode=code))
    print("Batch skip PASS")

def run():
    key=profile_key()
    extract=winreg.CreateKey(key,"Extraction")
    values={n:(v,t) for n,v,t in (winreg.EnumValue(extract,i) for i in range(winreg.QueryInfoKey(extract)[1]))}
    try: old=winreg.QueryValueEx(key,"CleanMetadata")
    except FileNotFoundError: old=None
    try:
        winreg.SetValueEx(key,"CleanMetadata",0,winreg.REG_DWORD,1)
        structural()
        filtering(key)
        sorting()
        conflicts()
        safety()
        extra()
        batch()
        failure_paths()
    finally:
        if old: winreg.SetValueEx(key,"CleanMetadata",0,old[1],old[0])
        else: winreg.DeleteValue(key,"CleanMetadata")
        for n in ["PathHistory","SplitDest","ExtractMode","OverwriteMode","ShowPassword","Security","ElimDup"]:
            if n in values: winreg.SetValueEx(extract,n,0,values[n][1],values[n][0])
            else:
                try: winreg.DeleteValue(extract,n)
                except FileNotFoundError: pass
        extract.Close()
        key.Close()
        data=dict(system=platform.platform(),python=sys.version,app=str(APP),engine=digest((APP/"7z.dll").read_bytes()),
            sample="Synthetic, unencrypted. Python zipfile/tarfile (UTF-8 or ASCII), bundled 7-Zip 26.06 solid 7z",
            fsEncoding=sys.getfilesystemencoding(),records=records)
        (OUT/"results.json").write_text(json.dumps(data,ensure_ascii=False,indent=2),encoding="utf-8")
        print(len(records),"passed",flush=True)
if __name__=="__main__": run()
