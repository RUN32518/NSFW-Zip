"""Exercise the Honeyview fallback prompt in a verified disposable build."""
import runpy
import secrets
from pathlib import Path
from contextlib import contextmanager

globals().update({k:v for k,v in runpy.run_path(str(Path(__file__).with_name('test-extraction.py'))).items() if not k.startswith('__')})
engine,viewer=map(Path,sys.argv[1:])
lab=isolation.preview_engine(engine)
isolation.require(viewer==lab/'viewer.exe' and isolation.digest(viewer)==os.environ['NSFW_PREVIEW_VIEWER'].lower(),
                  'Expected isolated viewer stub')
shutil.copyfile(engine,APP/'NSFW-Zip.exe')
stub=APP/'Honeyview.exe'
shutil.copyfile(viewer,stub)
scratch=isolation.local(OUT/'temp')
scratch.mkdir()
env=dict(os.environ,TMP=str(scratch),TEMP=str(scratch))
user.SetProcessDPIAware()

def wait(fn):
    for _ in range(200):
        result=fn()
        if result:return result
        time.sleep(.04)
    raise AssertionError('Timed out waiting for test window or files')

def child(parent,ident):
    matches=[]
    @enum
    def collect(w,_):
        if user.GetDlgCtrlID(w)==ident and user.IsWindowVisible(w):matches.append(w)
        return 1
    user.EnumChildWindows(parent,collect,0)
    return next(iter(matches),None)

@contextmanager
def opened(path,lang='zh-cn',row=0):
    with profile_key() as key:
        winreg.SetValueEx(key,'Lang',0,winreg.REG_SZ,lang)
        winreg.SetValueEx(key,'UseHoneyview',0,winreg.REG_DWORD,1)
        winreg.SetValueEx(key,'ImageViewerPath',0,winreg.REG_SZ,str(stub))
        with winreg.CreateKey(key,'FM') as fm:
            winreg.SetValueEx(fm,'ListMode',0,winreg.REG_DWORD,3)
    assert isolation.digest(stub)==os.environ['NSFW_PREVIEW_VIEWER'].lower()
    assert isolation.digest(APP/'NSFW-Zip.exe')==isolation.digest(engine)
    assert not (config/'Passwords.dat').exists()
    before=isolation.digest(path)
    isolation.verify()
    p=subprocess.Popen([APP/'NSFW-Zip.exe',path],cwd=OUT,env=env)
    main=None
    try:
        def window(condition):
            return next((w for w in windows(p.pid) if condition(w)),None)
        main=wait(lambda:window(lambda w:path.name in label(w) and child(w,6383)))
        time.sleep(.15)
        panel=user.GetParent(child(main,6383))
        views=[]
        @enum
        def find(w,_):
            name=c.create_unicode_buffer(80)
            user.GetClassNameW(w,name,80)
            if name.value=='SysListView32' and user.IsWindowVisible(w):views.append(w)
            return 1
        user.EnumChildWindows(panel,find,0)
        view,=views
        for vk in [36]+[40]*row:
            user.PostMessageW(view,256,vk,0)
            user.PostMessageW(view,257,vk,0)
        time.sleep(.1)
        assert send(view,0x100c,-1,1)==row
        user.PostMessageW(main,273,540,0)
        def question():
            return window(lambda w:get(w,6) and get(w,7) and get(w,65535))
        q=wait(question)
        assert not list(scratch.iterdir())
        assert not window(lambda w:get(w,6311) and get(w,120) and user.IsWindowEnabled(w))
        assert send(q,0x400,0,None)&65535==7  # DM_GETDEFID, IDNO
        yield main,q,window,question
    finally:
        if main and user.IsWindowEnabled(main):user.PostMessageW(main,16,0,0)
        try:p.wait(4)
        except subprocess.TimeoutExpired:p.kill();p.wait()
        isolation.verify()
    assert p.returncode==0 and not (config/'Passwords.dat').exists()
    assert before==isolation.digest(path)
    assert not list(scratch.iterdir())

def answer(q,yes):
    user.PostMessageW(q,273,6 if yes else 7,0)
    wait(lambda:not user.IsWindow(q))

def check_cancel(lang):
    path=OUT/(lang+'.zipx')
    with zipfile.ZipFile(path,'w',zipfile.ZIP_DEFLATED) as z:
        z.writestr('1.bmp',b'X'*256)
        z.writestr('sub/2.jpg',b'Y'*768)
        z.writestr('3.txt',b'Z'*12)
    with opened(path,lang,1) as (main,q,_,_):
        text=label(get(q,65535))
        required=('2 张图片','明文','关闭 Honeyview','文件管理器退出') if lang=='zh-cn' else (
            '2 images','unencrypted','Honeyview closes','file manager exits')
        assert all(part in text for part in (*required,'1.00 KiB'))
        answer(q,False)
        wait(lambda:user.IsWindowEnabled(main))
        assert not list(scratch.iterdir())
    print('PASS first confirmation, nested images, default No and no temp files',lang,flush=True)

def check_mixed():
    path=OUT/'mixed.zip'
    secret=secrets.token_hex(12)
    public,locked=b'P'*100,b'L'*300
    with zipfile.ZipFile(path,'w') as z:z.writestr('1.bmp',public)
    (OUT/'2.bmp').write_bytes(locked)
    subprocess.run([APP/'7z.exe','a','-tzip','-p','-mem=AES256',path,'2.bmp'],cwd=OUT,
                   input=((secret+'\n')*2).encode(),check=True,timeout=15,
                   stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
    path=path.rename(OUT/'mixed.zipx')
    with opened(path,'en') as (main,q,window,_):
        text=label(get(q,65535))
        assert all(s in text for s in ('1 image ','100 bytes','Locked images will be skipped'))
        answer(q,True)
        wait(lambda:user.IsWindowEnabled(main))
        assert not window(lambda w:get(w,6311) and get(w,120) and user.IsWindowEnabled(w))
        files=list(scratch.rglob('*.bmp'))
        assert len(files)==1 and files[0].read_bytes()==public
        # The stub stays open for 3 seconds. Its exit must release this session.
        wait(lambda:not list(scratch.iterdir()))
    print('PASS public image skips locked member and viewer exit cleans up',flush=True)
    for cancel in (True,False):
        with opened(path,'zh-cn',1) as (main,q,window,_):
            text=label(get(q,65535))
            assert all(s in text for s in ('2 张图片','400 字节','明文')) and '跳过' not in text
            answer(q,True)
            # The progress window also has control 120. Require the password dialog label.
            prompt=wait(lambda:window(lambda w:get(w,6311) and get(w,120) and user.IsWindowEnabled(w)))
            if not cancel:send(get(prompt,120),12,0,c.c_wchar_p(secret))
            user.PostMessageW(prompt,273,2 if cancel else 1,0)
            wait(lambda:user.IsWindowEnabled(main))
            if cancel:assert not list(scratch.iterdir())
            else:
                files=sorted(scratch.rglob('*.bmp'))
                assert [f.read_bytes() for f in files]==[public,locked]
                # The short-lived stub behaves like a single-instance handoff.
    print('PASS password only after consent, cancel, decrypted contents and manager exit cleanup',flush=True)

def check_large(count):
    path=OUT/f'large-{count}.zipx'
    with zipfile.ZipFile(path,'w',zipfile.ZIP_DEFLATED,compresslevel=1) as z:
        if count>1:
            for i in range(count):z.writestr(f'{i:05}.bmp',b'x')
        else:
            block=bytes(1<<20)
            with z.open('1.bmp','w') as f:
                for _ in range(513):f.write(block)
    with opened(path) as (main,q,_,question):
        expected='5001 张图片' if count>1 else '513.00 MiB'
        assert expected in label(get(q,65535))
        answer(q,True)
        again=wait(question)
        assert send(again,0x400,0,None)&65535==7
        assert expected in label(get(again,65535))
        assert not list(scratch.rglob('*.bmp'))
        answer(again,False)
        wait(lambda:user.IsWindowEnabled(main))
        assert not list(scratch.iterdir())
    print('PASS second confirmation and cancellation',expected,flush=True)

for lang in ('zh-cn','en'):check_cancel(lang)
check_mixed()
check_large(5001)
check_large(1)
