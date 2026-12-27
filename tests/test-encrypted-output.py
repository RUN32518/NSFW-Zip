"""Exercise ordinary encrypted output with synthetic data in a fresh build folder."""
from pathlib import Path
import runpy
import secrets

globals().update({k:v for k,v in runpy.run_path(str(Path(__file__).with_name("test-credentials.py"))).items()
                  if not k.startswith("__")})
secret=secrets.token_hex(16)
second=secrets.token_hex(16)
payload=os.urandom(131072)
old=b"unchanged"
archive=OUT/"data.zip"
broken=OUT/"damaged.zip"
mixed=OUT/"two.zip"
secure=OUT/"secure.7z"

def write_zip(path,entries):
    with pyzipper.AESZipFile(path,"w",encryption=pyzipper.WZ_AES) as z:
        for name,key in entries:
            z.setpassword(key.encode())
            z.writestr(name,payload)

write_zip(archive,[("test.bin",secret)])
data=bytearray(archive.read_bytes())
data[4000]^=1
broken.write_bytes(data)
write_zip(mixed,[("one.bin",secret),("test.bin",second)])
with py7zr.SevenZipFile(secure,"w",password=secret) as z:
    z.writestr(payload,"test.bin")

def check(case,actions,expected,src=archive,existing=True,mode="-aoa",ok=True):
    dest=OUT/case
    dest.mkdir()
    target=dest/"test.bin"
    if existing: target.write_bytes(old)
    if case=="readonly": target.chmod(0o444)
    lock=target.open("rb") if case=="locked" else None
    checksum=digest(src.read_bytes())
    p=subprocess.Popen([gui,"x",mode,"-o"+str(dest),src],cwd=OUT)
    end=time.monotonic()+10
    seen=[]
    def submit(dialog, button=1):
        # click posts asynchronously. A busy desktop may still enumerate the
        # same dialog on the next poll. Wait for this specific window to close
        # before consuming the next expected action, including a real retry.
        click(dialog,button)
        while user.IsWindowVisible(dialog) and p.poll() is None:
            if time.monotonic()>end: raise TimeoutError((case,seen))
            time.sleep(.005)
    try:
        while p.poll() is None:
            time.sleep(.045)
            if time.monotonic()>end: raise TimeoutError((case,seen))
            for w in windows(p.pid):
                if not user.IsWindowEnabled(w): continue
                if get(w,6311) and get(w,120):
                    seen.append("prompt")
                    assert actions,(case,seen)
                    assert (target.read_bytes()==old if existing else not target.exists()),case
                    act=actions.pop(0)
                    if act=="cancel":
                        submit(w,2)
                    elif act=="stop":
                        assert list(dest.glob(".nsz-*.tmp"))
                        p.kill()
                        p.wait()
                        break
                    elif act=="skip":
                        submit(w,6311)
                    else:
                        if act=="race": target.write_bytes(old)
                        put(get(w,120),{"good":secret,"race":secret,"bad":second,"next":second}[act])
                        submit(w)
                elif get(w,3505) and get(w,440):
                    seen.append("conflict")
                    assert actions and actions.pop(0)=="yes",(case,seen)
                    submit(w,6)
                elif get(w,2) and any(x in label(get(w,2)) for x in ("Close","关闭")):
                    seen.append("completion")
                    user.PostMessageW(w,16,0,0)
                elif get(w,65535) and get(w,20):
                    seen.append("message")
                    click(w,1 if get(w,1) else 2)
        assert not actions and (p.returncode==0)==ok,(case,p.returncode,seen)
        assert digest(src.read_bytes())==checksum
        assert tree(dest)=={key:digest(value) for key,value in expected.items()},(case,list(tree(dest)))
        print(case,"PASS",seen,flush=True)
    finally:
        if lock: lock.close()
        if p.poll() is None: p.kill();p.wait()

if __name__=="__main__":
    keep={"test.bin":old}
    new={"test.bin":payload}
    check("new-cancel",["bad","cancel"],{},existing=False,ok=False)
    check("keep-cancel",["bad","cancel"],keep,ok=False)
    check("ask-before-cancel",["yes","bad","yes","cancel"],keep,mode="-bd",ok=False)
    check("ask-replace",["yes","good"],new,mode="-bd")
    check("retry",["bad","good"],new)
    check("skip",["skip"],keep,ok=False)
    check("ordinary-7z",["bad","good"],new,secure)
    check("corrupt",["good","cancel"],keep,broken,ok=False)
    check("locked",["good"],keep,ok=False)
    check("readonly",["good"],new)
    check("rename-new",["good"],dict(keep,**{"test_1.bin":payload}),mode="-aou")
    check("rename-existing",["good"],dict(new,**{"test_1.bin":old}),mode="-aot")
    check("rename-cancel",["bad","cancel"],keep,mode="-aot",ok=False)
    check("mixed-retry",["good","next"],{"one.bin":payload,"test.bin":payload},mixed,False,"-aou")
    check("race",["race"],keep,existing=False,ok=False)
    check("terminate",["stop"],keep,ok=False)
