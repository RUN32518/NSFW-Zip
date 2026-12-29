"""Stage 4, Windows x64 only. Use a fresh portable vault."""
import runpy
import secrets
import zlib
globals().update({k:v for k,v in runpy.run_path(str(__import__("pathlib").Path(__file__).with_name("test-extraction.py"))).items() if not k.startswith("__")})
sys.path.insert(0,str(ROOT/"build/fixtures-lib"))
import pyzipper
import py7zr
vault=config/"Passwords.dat"
gui=APP/"NSFW-ZipG.exe"
password="  中文！"+secrets.token_hex(6)+" "
other="テスト"+secrets.token_hex(6)
blob=None

def make(name,filename,cp="utf8",pw=b"",flag=False,alias=None):
    # A one-file STORE fixture permits independent raw name and ZipCrypto bytes.
    raw=filename.encode(cp)
    flags=int(bool(pw)) | (2048 if flag else 0)
    extra=b""
    if alias:
        u=b"\1"+struct.pack("<I",zlib.crc32(raw))+alias.encode()
        extra=struct.pack("<HH",0x7075,len(u))+u
    data=b"payload"
    crc=zlib.crc32(data)
    body=data
    if pw:
        a,b,d=0x12345678,0x23456789,0x34567890
        def step(n,v):
            return zlib.crc32(bytes([v]),n^0xffffffff)^0xffffffff
        def update(v):
            nonlocal a,b,d
            a=step(a,v)
            b=((b+(a&255))*134775813+1)&0xffffffff
            d=step(d,b>>24)
        for v in pw: update(v)
        out=bytearray()
        for v in os.urandom(11)+bytes([crc>>24])+data:
            x=d|2
            out.append(v^((x*(x^1)>>8)&255))
            update(v)
        body=bytes(out)
    h=(20,flags,0,0,0x5821,crc,len(body),len(data),len(raw),len(extra))
    local=struct.pack("<I5H3I2H",0x04034b50,*h)+raw+extra+body
    directory=struct.pack("<I6H3I5H2I",0x02014b50,20,*h,0,0,0,0,0)+raw+extra
    path=OUT/(name+".zip")
    path.write_bytes(local+directory+struct.pack("<I4H2IH",0x06054b50,0,0,1,1,len(directory),len(local),0))
    return path

def put(w,t):
    assert w and send(w,12,0,c.c_wchar_p(str(t)))

def choose(w,i,cp):
    box=get(w,i)
    for n in range(send(box,0x146,0,None)):
        if send(box,0x150,n,None)==cp:
            send(box,0x14e,n,None)
            send(w,273,i+65536,box)
            return
    raise AssertionError(cp)

def click(w,i=1):
    user.PostMessageW(w,273,i,0)

def combo(w,index=0):
    box=get(w,120)
    assert send(box,0x147,0,None)==-1
    assert send(box,0x146,0,None)==4
    for i,expected in enumerate(["作者 A\t旧作品","作者 B",other+"\t通用",other]):
        buf=c.create_unicode_buffer(65536)
        send(box,0x148,i,buf)
        assert buf.value==expected
    send(box,0x14e,index,None)
    send(w,273,120+65536,box)
    time.sleep(.09)

def wait_for(pid,fn):
    end=time.monotonic()+4
    while time.monotonic()<end:
        for w in windows(pid):
            if fn(w): return w
        time.sleep(.04)
    raise AssertionError([label(h) for h in windows(pid)])

def manager(w,pid):
    global blob
    click(w,6305)
    v=wait_for(pid,lambda h:get(h,109) and get(h,108))
    for a,b,d in [("作者 A",password,"旧作品"),("作者 B",password,""),("",other,"通用"),("",other,""),("临时",other,"")]:
        for i,t in enumerate([a,b,d]): put(get(v,102+i),t)
        send(v,273,105,None)
    click(v,105)
    alert=wait_for(pid,lambda h:h!=v and h!=w and label(h)=='NSFW-Zip')
    user.PostMessageW(alert,16,0,0)
    time.sleep(.09)
    put(get(v,102),"edited")
    for cmd in [106,108,109,107]: send(v,273,cmd,None)
    assert send(get(v,101),0x1004,0,None)==4
    click(v)
    wait_for(pid,lambda h:h==w and user.IsWindowEnabled(h))
    blob=vault.read_bytes()
    assert all(t.encode(enc) not in blob for t in [password,other] for enc in ["utf8","utf-16-le"])
    time.sleep(.1)

def exercise(case,files,actions,expected,dialog=False,success=True):
    dest=OUT/case
    args=[gui,"x","-ad",*files] if dialog else [gui,"--auto",*files,"--output",dest]
    p=subprocess.Popen(list(map(str,args)),cwd=OUT)
    end=time.monotonic()+10
    seen=[]
    try:
        while p.poll() is None:
            if time.monotonic()>end: raise TimeoutError(case,seen)
            time.sleep(.055)
            for w in windows(p.pid):
                if not user.IsWindowEnabled(w): continue
                if get(w,6305) and get(w,120):
                    kind="extract" if get(w,6306) else "prompt"
                    seen.append(kind)
                    assert actions,(case,seen)
                    act=actions.pop(0)
                    if act=="escape":
                        box=get(w,120)
                        send(box,0x14f,1,None)
                        assert send(box,0x157,0,None)
                        user.PostMessageW(box,256,27,0)
                        time.sleep(.12)
                        assert user.IsWindow(w) and not send(box,0x157,0,None)
                        user.PostMessageW(box,256,27,0)
                        continue
                    if act=="cancel": click(w,2);continue
                    if act=="close": user.PostMessageW(w,16,0,0);continue
                    if act=="skip": click(w,6311);continue
                    pw,cp,*opts=act
                    box=get(w,120)
                    assert send(box,0x147,0,None)==-1 and not label(box)
                    if kind=="extract":
                        # The destination below is complete, including on a fresh profile.
                        if send(get(w,131),0xf0,0,None):
                            send(get(w,131),0xf5,0,None)
                        send(get(w,100),0x14e,c.c_size_t(-1).value,None)
                        put(get(w,100),dest)
                        choose(w,6306,932)
                    if "show" in opts:
                        send(get(w,3803),0xf1,1,None)
                        send(w,273,3803,get(w,3803))
                    if "remember" in opts: assert send(get(w,3803),0xf0,0,None)==1
                    if "create" in opts: manager(w,p.pid)
                    if "reuse" in opts:
                        assert user.IsWindowVisible(get(w,6310))
                        send(get(w,6310),0xf1,1,None)
                    assert bool(user.IsWindowVisible(get(w,6307)))==(cp is not None)
                    if cp is not None: choose(w,6307,cp)
                    if "select" in opts: combo(w)
                    else: put(box,pw)
                    if "edit" in opts: put(box,pw)
                    click(w)
                elif get(w,6306) and get(w,110):
                    seen.append("preview")
                    choose(w,6306,actions.pop(0))
                    assert label(get(w,110)).strip()==expected[0]
                    click(w)
                elif get(w,65535) and get(w,20):
                    seen.append("message")
                    click(w,1 if get(w,1) else 2)
                elif get(w,2) and any(x in label(get(w,2)) for x in ["Close","关闭"]):
                    seen.append("done")
                    user.PostMessageW(w,16,0,0)
        assert not actions and (p.returncode==0)==success,(case,p.returncode,seen,len(actions))
        if case.startswith("rar"):
            dest=dest/case
            assert sorted(tree(dest))==expected and len(set(tree(dest).values()))==1
            assert (dest/expected[0]).stat().st_size==(2048 if case.startswith("rar5") else 0)
        else:
            assert tree(dest)=={f:digest(b"payload") for f in expected},(case,list(tree(dest)))
        assert all(f.exists() for f in files)
        if blob: assert vault.read_bytes()==blob
        print(case,"PASS",*seen,flush=True)
    finally:
        if p.poll() is None: p.kill();p.wait()

def file_manager(use_vault=True):
    import psutil
    src=make("browse","日本語のテスト.txt","cp932")
    before=digest(src.read_bytes())
    for path in [src,src,OUT/"secureTrue.7z"]:
        p=subprocess.Popen([APP/"NSFW-Zip.exe",path])
        main=None
        try:
            if path!=src:
                for pw in [password,other]:
                    prompt=wait_for(p.pid,lambda h:get(h,6311))
                    assert not user.IsWindowVisible(get(prompt,6307))
                    put(get(prompt,120),pw)
                    click(prompt)
                    time.sleep(.25)
            main=wait_for(p.pid,lambda h:str(path) in label(h))
            time.sleep(.2)
            if path!=src:
                print("browse encrypted headers PASS",flush=True)
                continue
            if not hasattr(file_manager,"opened"):
                click(main,900)
                sheet=wait_for(p.pid,lambda h:h!=main and "NSFW-Zip" in label(h))
                time.sleep(.15)
                for tab,i in [(6,6313),(7,6305)]:
                    assert send(sheet,0x400+101,tab,None)
                    time.sleep(.1)
                    controls=[]
                    @enum
                    def child(w,_):
                        if user.GetDlgCtrlID(w)==i and user.IsWindowVisible(w): controls.append(w)
                        return 1
                    user.EnumChildWindows(sheet,child,0)
                    assert controls
                click(sheet,2)
                time.sleep(.12)
                click(main,903)
                v=wait_for(p.pid,lambda h:get(h,108) and get(h,109))
                assert send(get(v,101),0x1004,0,None)==(4 if use_vault else 0)
                click(v,2)
                time.sleep(.15)
                click(main,1073)
                popup=wait_for(p.pid,lambda h:send(h,0x1e1,0,None))
                menu=send(popup,0x1e1,0,None)
                assert user.GetMenuItemCount(menu)==8
                for _ in range(12):
                    if user.GetMenuState(menu,3,0x400)&128: break
                    assert user.PostMessageW(popup,256,40,0x1500001)
                    time.sleep(.095)
                else: raise AssertionError("GBK menu selection failed")
                assert user.PostMessageW(popup,256,13,0x1c0001)
                time.sleep(.35)
                expected=936
                file_manager.opened=True
            else: expected=932
            click(main,1071)
            time.sleep(.48)
            children=psutil.Process(p.pid).children()
            assert len(children)==1,[label(h) for h in windows(p.pid)]
            w=wait_for(children[0].pid,lambda h:get(h,6306) and get(h,6307))
            box=get(w,6306)
            actual=send(box,0x150,send(box,0x147,0,None),None)
            click(w,2)
            children[0].wait(3)
            assert actual==expected,(actual,expected)
            print("browse and extract",expected,"PASS",flush=True)
        finally:
            if main: user.PostMessageW(main,16,0,0)
            try: p.wait(2)
            except subprocess.TimeoutExpired: p.kill();p.wait()
    assert digest(src.read_bytes())==before

def rar_cases():
    import ast
    package=ROOT/"build/rarfile-4.2.tar.gz"
    if not package.exists():
        print("RAR fixtures absent, skipping RAR cases")
        return
    assert digest(package.read_bytes())=="8e1c8e72d0845ad2b32a47ab11a719bc2e41165ec101fd4d3fe9e92aa3f469ef"
    with tarfile.open(package) as f:
        base="rarfile-4.2/test/"
        # Read the fixture's known input, without executing any third-party test code.
        src=ast.parse(f.extractfile(base+"test_reading.py").read())
        known=next(node.args[0].value for node in ast.walk(src) if isinstance(node,ast.Call)
                   and getattr(node.func,"attr","")=="setpassword" and isinstance(node.args[0],ast.Constant))
        for name in ["rar3-comment-psw","rar3-comment-hpsw","rar5-psw","rar5-hpsw"]:
            path=OUT/(name+".rar")
            path.write_bytes(f.extractfile(base+"files/"+path.name).read())
            names=["file1.txt","file2.txt"] if name.startswith("rar3") else ["stest1.txt","stest2.txt"]
            exercise(name,[path],[(known,None)],names)
            if "-hpsw" in name:
                plain=name.replace("-hpsw","-psw")
                assert tree(OUT/name/name)==tree(OUT/plain/plain)

def suite(key,use_vault=True):
    for i,(cp,text) in enumerate([("ascii","plain.txt"),("utf8","资料😀.txt"),("gbk","简体中文说明文件.txt"),
            ("cp932","日本語のテスト.txt"),("cp950","繁體中文測試檔案.txt"),("cp949","한국어테스트.txt")]):
        exercise("auto-"+cp,[make(str(i),text,cp)],[],[text])
    exercise("marked",[make("flag","中文😀.txt",flag=True)],[],["中文😀.txt"])
    exercise("unicode-extra",[make("extra","旧.txt","gbk",alias="新😀.txt")],[],["新😀.txt"])
    winreg.SetValueEx(key,"PreviewUncertain",0,winreg.REG_DWORD,1)
    exercise("preview",[make("short","中.txt","gbk")],[936],["中.txt"])
    winreg.SetValueEx(key,"PreviewUncertain",0,winreg.REG_DWORD,0)
    a=make("a","日本語のテスト.txt","cp932",password.encode("gbk"))
    b=make("b","b.txt",pw=password.encode("gbk"))
    d=make("c","作品.txt",pw=other.encode("cp932"),flag=True)
    ab=["日本語のテスト.txt","b.txt"]
    if use_vault:
        exercise("vault",[a],[(password,936,"create","select","show")],ab[:1],True)
        exercise("manual",[a,b],[(password,936,"select","remember"),(password,936)],ab)
    else:
        print("SKIP vault storage, selection and show-password persistence",flush=True)
        exercise("manual",[a,b],[(password,936),(password,936)],ab)
    long_pw=secrets.token_hex(100)+"! + － "
    long_zip=make("long","long.txt",pw=long_pw.encode())
    exercise("long-password",[long_zip],[(long_pw,65001)],["long.txt"])
    exercise("encoding-retry",[b],[(password,1252),(password,936)],ab[1:])
    exercise("ordinary-retry",[a],[(other,936),(password,936)],ab[:1],True)
    exercise("retry",[a],[(other,936),(password,936)],ab[:1])
    correction=(other,932,"select","edit") if use_vault else (other,932)
    exercise("reuse",[a,b,d],[(password,936,"reuse"),correction],ab+["作品.txt"])
    exercise("skip",[a,b],["skip",(password,936)],ab[1:],success=False)
    for act in ["cancel","close","escape"]:
        exercise(act,[a,b],[act],[],success=False)
    for bits in (128,192,256):
        path=OUT/("aes"+str(bits)+".zip")
        with pyzipper.AESZipFile(path,"w",encryption=pyzipper.WZ_AES) as z:
            z.setpassword(other.encode())
            z.setencryption(pyzipper.WZ_AES,nbits=bits)
            z.writestr("data.txt",b"payload")
        exercise("zip-aes"+str(bits),[path],[(other,65001)],["data.txt"])
    for header in [False,True]:
        path=OUT/("secure"+str(header)+".7z")
        with py7zr.SevenZipFile(path,"w",password=other,header_encryption=header) as z:
            z.writestr(b"payload","data.txt")
        exercise("7z-"+str(header),[path],[(password,None),(other,None)],["data.txt"])
    content=path.read_bytes()
    first=OUT/"split.7z.001"
    first.write_bytes(content[:len(content)//2])
    (OUT/"split.7z.002").write_bytes(content[len(content)//2:])
    exercise("encrypted-split",[first],[(other,None)],["data.txt"])

if __name__=="__main__":
    if vault.exists(): raise RuntimeError("Expected an empty private vault")
    key=profile_key()
    ex=winreg.CreateKey(key,"Extraction")
    fm=winreg.CreateKey(key,"FM")
    saved={}
    for reg,fields in [(fm,"PanelPath0 PanelPath1 FolderHistory Position ListMode Panels FolderShortcuts FlatViewArc0 FlatViewArc1"),(key,"FileCP PasswordCP PreviewUncertain"),(ex,"PathHistory SplitDest ExtractMode OverwriteMode ShowPassword Security ElimDup")]:
        for n in fields.split():
            try: saved[reg,n]=winreg.QueryValueEx(reg,n)
            except FileNotFoundError: saved[reg,n]=None
    try:
        for n in ["FileCP","PasswordCP","PreviewUncertain"]: winreg.SetValueEx(key,n,0,winreg.REG_DWORD,0)
        use_vault="--no-vault" not in sys.argv
        suite(key,use_vault)
        file_manager(use_vault)
        rar_cases()
    finally:
        if blob and vault.exists() and vault.read_bytes()==blob: vault.unlink()
        for (reg,n),v in saved.items():
            if v: winreg.SetValueEx(reg,n,0,v[1],v[0])
            else:
                try: winreg.DeleteValue(reg,n)
                except FileNotFoundError: pass
