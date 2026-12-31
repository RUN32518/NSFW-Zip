"""Synthetic batch tests in a disposable profile. Run scripts/test-batch.ps1."""
import runpy,os,threading
from pathlib import Path
globals().update({k:v for k,v in runpy.run_path(str(Path(__file__).with_name("test-credentials.py"))).items() if not k.startswith('__')})
g=APP/'NSFW-ZipG.exe'
probe=ROOT/'build'/'shell-layout-portable.exe'
menu_title='NSFW-Zip Portable'
shell=APP/'NSFW-ZipShell.dll'
key=profile_key()
fm=winreg.CreateKey(key,'FM')
ex=winreg.CreateKey(key,'Extraction')
def snapshot(k):
    return {n:(v,t) for n,v,t in (winreg.EnumValue(k,i) for i in range(winreg.QueryInfoKey(k)[1]))}
def restore(k,s,keys):
    for n in keys:
        if n in s: winreg.SetValueEx(k,n,0,s[n][1],s[n][0])
        else:
            try:winreg.DeleteValue(k,n)
            except FileNotFoundError:pass
prev=snapshot(key)
saved=snapshot(fm)
hist=snapshot(ex)
def switch(n,v):
    winreg.SetValueEx(key,n,0,winreg.REG_DWORD,v)
def menu(path,command=None):
    r=subprocess.run([probe,shell,path]+([command] if command else []),stdout=subprocess.PIPE,timeout=8,check=True)
    return [x.split("|") for x in r.stdout.decode("utf8").splitlines() if x]
def fixture(n):
    p=OUT/n
    p.mkdir()
    return p
def start():
    for n in ['MenuLayout1','OpenOutput','PermanentDelete','FileCP','PreviewUncertain','PasswordCP']:
        if n in prev:winreg.DeleteValue(key,n)
    winreg.SetValueEx(key,"Lang",0,1,"zh-cn")
    switch("CleanMetadata",1)
    switch("PermanentDelete",1)
def reset():
    restore(key,prev,'MenuLayout1 BatchSound OpenOutput PermanentDelete FileCP PreviewUncertain PasswordCP CleanMetadata Lang'.split())
    restore(fm,saved,'PanelPath0 PanelPath1 FolderHistory Position ListMode Panels FolderShortcuts FlatViewArc0 FlatViewArc1 ShowDots ShowRealFileIcons FullRow ShowGrid SingleClick AlternativeSelection ShowSystemMenu'.split())
    restore(ex,hist,"PathHistory SplitDest ExtractMode OverwriteMode ShowPassword Security ElimDup".split())

def execute(args,ok=True,actions=None):
    if actions:
        status,seen=drive([g,*args],actions)
    else:
        seen=[]
        p=subprocess.Popen([g,*args],cwd=OUT)
        end=time.monotonic()+10
        closing={}
        try:
            while p.poll() is None:
                assert time.monotonic()<end,(args,seen,[(label(w),user.IsWindowEnabled(w)) for w in windows(p.pid)])
                time.sleep(.035)
                # The progress button changes to Close just before its modal
                # result opens. Let the modal take ownership before closing.
                active=[w for w in windows(p.pid) if user.IsWindowEnabled(w)]
                reports=[w for w in active if get(w,65535) and get(w,20)]
                if reports:
                    for w in reports:
                        seen.append(label(get(w,65535)))
                        user.PostMessageW(w,16,0,0)
                    continue
                for w in active:
                    button=get(w,2)
                    if button and ('关闭' in label(button) or 'Close' in label(button)):
                        now=time.monotonic()
                        if now-closing.setdefault(w,now)>.2 and user.IsWindowEnabled(w):
                            user.PostMessageW(w,16,0,0)
        finally:
            if p.poll() is None:p.kill();p.wait()
        status=p.returncode
    assert (status==0)==ok,(args,status,str(seen)[:250])
    return seen

def split(d,leaf='set',ext='7z'):
    raw=d/(leaf+'.bin')
    raw.write_bytes(os.urandom(24000))
    subprocess.run([APP/'7z.exe','a','-v10k',leaf+'.'+ext,raw.name],cwd=d,check=True,stdout=subprocess.DEVNULL)
    raw.rename(d/(leaf+'.original'))
    vols=sorted(d.glob(leaf+'.'+ext+'.*'))
    assert len(vols)==3
    return vols

def open_page(index,app=APP):
    p=subprocess.Popen([app/"NSFW-Zip.exe",OUT])
    main=wait_for(p.pid,lambda w:str(OUT) in label(w))
    time.sleep(.15)
    click(main,900)
    sheet=wait_for(p.pid,lambda h:h!=main and "NSFW-Zip" in label(h))
    time.sleep(.09)
    assert send(sheet,0x400+101,index,None)
    time.sleep(.1)
    return p,main,sheet
def page(sheet,i):
    found=[]
    @enum
    def enum_child(w,_):
        if user.IsWindowVisible(w) and get(w,i):found.append(w)
        return 1
    user.EnumChildWindows(sheet,enum_child,0)
    return found[0]
def finish(p,main,sheet,ok):
    click(sheet,1 if ok else 2)
    time.sleep(.22)
    user.PostMessageW(main,16,0,0)
    try:p.wait(2)
    finally:
        if p.poll() is None:p.kill();p.wait()
def editor(sample):
    p,main,sheet=open_page(1)
    try:
        v=page(sheet,6353)
        box=get(v,6353)
        def on(i):send(v,273,i,get(v,i))
        def labels():
            vals=[]
            for k in range(send(box,0x18b,0,None)):
                buf=c.create_unicode_buffer(512)
                send(box,0x189,k,buf)
                vals.append(buf.value)
            return vals
        assert "自动解压" in labels() and not any("并删除" in s for s in labels())
        commands=get(v,100)
        # The first checkbox independently toggles the regular extraction dialog.
        send(commands,0x201,1,8+(8<<16))
        send(commands,0x202,0,8+(8<<16))
        assert "解压文件..." not in labels()
        on(6354)
        assert len([s for s in labels() if '并删除' in s])==8
        assert "自动解压并删除" in labels()
        on(6350)
        assert len(labels())==3 and labels()[0]==menu_title+' ▶'
        assert labels()[1].startswith('─') and labels()[2]=="压缩文件预览"
        on(6354)
        assert labels()[0]==menu_title+' ▶'
        on(6357)
        on(6356)
        on(6357)
        assert labels()[1]==menu_title+' ▶'
        on(6358)
        assert labels()[2].startswith('─')
        on(6359)
        assert labels()[2].startswith('打开')
        send(box,0x186,1,None)
        on(6358)
        on(6351)
        assert labels()[0].startswith('打开')
        on(6350)
        assert labels()[1]==menu_title+' ▶'
        assert send(sheet,0x400+110,0,None)
        time.sleep(.1)
        both=menu(sample)
        assert both[0][2]=="NSFWZipOpen" and both[1][1]==menu_title and both[2][1]=='--',both
        assert any(l=='0' and v=='NSFWZip.Preview.0' for l,_,v in both),both
        assert any(l=='1' and v=='NSFWZip.SubPreview.0' for l,_,v in both),both
        for l in ('0','1'):
            assert len([a for a,b,vv in both if a==l and '永久删除源文件' in b])==8
        on(6351)
        on(6355)
        assert all(s.startswith('─') for s in labels())
        assert send(sheet,0x400+110,0,None)
        m=menu(sample)
        assert not any(x[1]==menu_title for x in m)
        on(6354)
    finally: finish(p,main,sheet,False)
    assert menu(sample)==m
    p,main,sheet=open_page(1)
    try:
        v=page(sheet,6353)
        box=get(v,6353)
        assert all(s.startswith('─') for s in labels())
        on(6354)
        on(6350)
        on(6355)
        on(6354)
    finally:finish(p,main,sheet,True)
    print("Menu editor, persistence and Shell order PASS",flush=True)
def settings():
    p,main,sheet=open_page(0)
    try:
        v=page(sheet,6363)
        lv=get(v,100)
        send(v,273,6363,get(v,6363))
        assert send(lv,0x1032,0,None)==send(lv,0x1004,0,None)>0
        send(v,273,6364,get(v,6364))
        assert not send(lv,0x1032,0,None)
        assert get(v,6365)
        assert send(sheet,0x400+101,4,None)
        time.sleep(.1)
        v=page(sheet,6360)
        assert send(get(v,6360),240,0,None)==0 and send(get(v,6362),0x147,0,None)==0
        assert send(get(v,2511),240,0,None)==0
        send(get(v,2511),245,0,None)
        send(get(v,6360),245,0,None)
        send(get(v,6362),0x14e,1,None)
        send(v,273,6362+65536,get(v,6362))
    except:
        finish(p,main,sheet,False)
        raise
    finish(p,main,sheet,True)
    assert snapshot(key)['BatchSound'][0]==1
    switch('BatchSound',0)
    assert snapshot(key)['OpenOutput'][0]==snapshot(key)['PermanentDelete'][0]==1
    switch('OpenOutput',0)
    print('Association selection, output and deletion defaults PASS',flush=True)


def outputs():
    for mode in ['--here','--to','--rename']:
        d=fixture(mode)
        x,y=[d/t/(t+'.zip') for t in 'AB']
        for z in (x,y):
            z.parent.mkdir()
            writezip(z,[('old/'+z.stem+'.txt','data')])
        for output in (None,d/'out'):
            execute([mode,x,y]+(['--output',output] if output else []))
            for z in (x,y):
                directory={'--here':'old','--to':z.stem+'/old','--rename':z.stem}[mode]
                assert z.exists() and ((output or z.parent)/directory/(z.stem+'.txt')).read_text()=='data'
        print('T27',mode,'PASS',flush=True)
    for kind in ('first','all','other','gap','mixed','short','long','zip'):
        d=fixture(kind)
        vols=split(d,ext='zip' if kind=='zip' else '7z')
        chosen=vols[:1] if kind=='first' else vols
        keep=kind in ('other','gap','long')
        if kind=='other':chosen=vols[1:2]
        if kind=='gap':
            vols[1].rename(d/'absent')
            chosen=vols[:1]
        extra=d/'set.7z.001.bak'
        extra.write_bytes(b'spare')
        if kind=='mixed':
            y=split(d,'Y')
            a,b=d/'a.zip',d/'z_bad.zip'
            writezip(a,[('A.txt','a')])
            b.write_bytes(b'invalid input')
            chosen=[a,b,*vols,*y]
        if kind in ('short','long'):
            held=vols[1].open('rb')
            if kind=='short':threading.Timer(.55,held.close).start()
        t=time.monotonic()
        try: execute(['--here',*chosen,'--delete'],not keep and kind!='mixed')
        finally:
            if kind in ('short','long'):held.close()
        elapsed=time.monotonic()-t
        if kind=='mixed':
            assert not a.exists() and b.exists() and not any(v.exists() for v in y)
        if kind=='long':assert 1.95<=elapsed<3.5
        if kind=='short':assert .50<=elapsed<2
        assert extra.read_bytes()==b'spare'
        assert all(v.exists()==keep for v in chosen if v in vols)
        if kind not in ('gap','other'):assert (d/'set.bin').read_bytes()==(d/'set.original').read_bytes()
        print("T28/32/33",kind,round(elapsed,2),"PASS",flush=True)
    for ext,codec in [('tar.gz','gz'),('tar.bz2','bz2'),('tar.xz','xz'),('tgz','gz'),('tbz2','bz2'),('txz','xz'),('tar','')]:
        d=fixture(ext)
        z=d/('sample.'+ext)
        with tarfile.open(z,'w:'+codec) as a:
            item=tarfile.TarInfo('old/OK.txt')
            item.size=3
            a.addfile(item,io.BytesIO(b'abc'))
        execute(['--rename',z,'--delete'])
        assert not z.exists() and (d/'sample/OK.txt').read_bytes()==b'abc'
        print('T29',ext,'PASS',flush=True)
    import gzip
    d=fixture('nested')
    bad=d/'bad.tar.gz'
    bad.write_bytes(gzip.compress(b'not tar'))
    execute(['--auto',bad,'--delete'],False)
    assert bad.exists()
    z=d/'outer.zip'
    inner=d/'original.zip'
    writezip(inner,[('1.txt','a')])
    writezip(z,[('inner.zip',inner.read_bytes())])
    execute(['--auto',z,'--delete'])
    assert not z.exists() and (d/'inner.zip').read_bytes()==inner.read_bytes() and not (d/'1.txt').exists()
    print('T29 nested/invalid PASS',flush=True)
    for action in ('skip','cancel','replace','auto'):
        d=fixture(action)
        z=d/'abc.zip'
        writezip(z,[('sample.txt','new')])
        out=d/'sample.txt'
        out.write_bytes(b'old')
        keep=action in ('skip','cancel')
        execute(['--auto',z,'--delete'],not keep,[(action,0)])
        assert z.exists()==keep and out.read_bytes()==(b'new' if action=='replace' else b'old')
        print('T30',action,'PASS',flush=True)
    for kind in ('goodmeta','badmeta','onlymeta','badfile','readonly','blocked'):
        d=fixture(kind)
        z=d/'abc.zip'
        with zipfile.ZipFile(z,'w') as f:
            f.writestr('__MACOSX/junk',b'marker')
            if kind!='onlymeta':f.writestr('src/1.txt',b'file1')
        if kind=='badmeta':z.write_bytes(z.read_bytes().replace(b'marker',b'xxxxxx'))
        if kind=='badfile':z.write_bytes(z.read_bytes().replace(b'file1',b'xxxxx'))
        if kind=='readonly':z.chmod(0o444)
        if kind=='blocked':(d/'block').write_bytes(b'block')
        execute(['--rename',z,'--delete']+(['--output',d/'block/child'] if kind=='blocked' else []),kind=='goodmeta')
        assert z.exists()==(kind!='goodmeta') and not list(d.rglob('junk'))
        if kind=='readonly':z.chmod(0o666)
        print("T30/31/34",kind,"PASS",flush=True)


def volumes():
    d=fixture('spanned')
    z=d/'spanned.zip'
    data=os.urandom(104000)
    with zipfile.ZipFile(z,'w') as f:f.writestr("1.bin",data)
    raw=bytearray(b'PK\x07\x08'+z.read_bytes())
    cd=raw.rindex(b'PK\x01\x02')
    eocd=raw.rindex(b'PK\x05\x06')
    struct.pack_into('<I',raw,cd+42,4)
    struct.pack_into('<HH',raw,eocd+4,1,1)
    struct.pack_into('<I',raw,eocd+16,cd-65536)
    vol=z.with_suffix('.z01')
    vol.write_bytes(raw[:65536])
    z.write_bytes(raw[65536:])
    execute(['--here',vol,z,'--delete'])
    assert (d/'1.bin').read_bytes()==data and not vol.exists() and not z.exists()
    print("T28 z01 + zip PASS",flush=True)
    if not (ROOT/'build/rarfile-4.2.tar.gz').is_file():
        print('SKIP optional RAR samples')
        return
    with tarfile.open(ROOT/'build/rarfile-4.2.tar.gz') as f:
        for prefix in ['rar3-old','rar3-vols','rar5-vols']:
            d=fixture(prefix)
            files=[]
            for n in f.getnames():
                if Path(n).name.startswith(prefix) and not n.endswith('.exp'):
                    file=d/Path(n).name
                    file.write_bytes(f.extractfile(n).read())
                    files.append(file)
            code,seen=drive([g,'--rename',*files,'--delete'],[])
            assert code==0 and len(files)==3 and not any(p.exists() for p in files),(code,files,seen)
            print("T28",prefix,"PASS",flush=True)


def safety():
    d=fixture("missing")
    a=d/'success.zip'
    writezip(a,[("1.txt","1")])
    execute(['--here',d/'missing.zip',a,a,'--delete'],False)
    assert (d/'1.txt').is_file() and not a.exists()
    print('Missing and duplicate inputs PASS',flush=True)
    for released in (True,False):
        d=fixture('held'+str(released))
        a=d/'a.zip'
        b=d/'b.zip'
        writezip(a,[('A.txt','a')])
        writezip(b,[('B.txt','b')])
        with a.open('rb') as held:
            if released:threading.Timer(.45,held.close).start()
            t=time.monotonic()
            result=execute(['--auto',a,b,'--delete'],released)
            dt=time.monotonic()-t
        assert (not a.exists())==released and not b.exists()
        assert (d/'A.txt').exists() and (d/'B.txt').exists()
        assert (.4<dt<2 if released else 1.95<dt<3.5)
        print('T33 single',released,round(dt,2),'PASS',flush=True)
    d=fixture('protect')
    a,b=d/'A.zip',d/'B.zip'
    writezip(a,[('B.zip','bad')])
    writezip(b,[('B.txt','good')])
    execute(['--here',a,b,'--delete'],False)
    assert a.exists() and (d/'B.txt').read_text()=='good'
    print('Protect selected inputs PASS',flush=True)
    d=fixture('changed')
    a=d/'source.zip'
    writezip(a,[("out.txt","before")])
    def change_source():
        deadline=time.monotonic()+2
        while not (d/'out.txt').exists() and time.monotonic()<deadline: time.sleep(.02)
        time.sleep(.2)
        held.close()
        a.rename(d/'source.old')
        a.write_bytes(b'replaced')
    with a.open('rb') as held:
        worker=threading.Thread(target=change_source)
        worker.start()
        try:execute(['--here',a,'--delete'],False)
        finally:worker.join()
    assert a.read_bytes()==b'replaced' and (d/'source.old').exists()
    print('T30 replaced source retained PASS',flush=True)


def password_and_dialog():
    for correct in (False,True):
        z=make('locked'+str(correct),'locked'+str(correct)+'.txt',pw=password.encode())
        p=subprocess.Popen([g,'--auto',z,'--delete'],cwd=OUT)
        prompts=0
        end=time.monotonic()+8
        try:
            while p.poll() is None:
                assert time.monotonic()<end,prompts
                time.sleep(.07)
                for w in windows(p.pid):
                    if not user.IsWindowEnabled(w):continue
                    if get(w,6305) and get(w,120):
                        prompts+=1
                        if prompts>1: click(w,2)
                        else:
                            choose(w,6307,65001)
                            put(get(w,120),password if correct else other)
                            click(w)
                    elif get(w,65535) and get(w,20):user.PostMessageW(w,16,0,0)
                    elif get(w,2) and "关闭" in label(get(w,2)):user.PostMessageW(w,16,0,0)
        finally:
            if p.poll() is None:p.kill();p.wait()
        assert prompts>0 and z.exists()!=correct and (OUT/('locked'+str(correct)+'.txt')).exists()==correct,(prompts,p.returncode,z)
        print("T30 password accepted" if correct else "T30 password rejected","PASS",flush=True)
    d=fixture('partial')
    z=d/'sample.zip'
    writezip(z,[('a.txt','one'),('b.txt','two')])
    for partial in (True,False):
        p=subprocess.Popen([g,'x','-ad',z]+(['a.txt'] if partial else []),cwd=d)
        try:
            w=wait_for(p.pid,lambda w:get(w,6366))
            assert bool(user.IsWindowEnabled(get(w,6366)))!=partial
            assert bool(user.IsWindowEnabled(get(w,6600)))!=partial
            assert not send(get(w,6366),240,0,None) and send(get(w,104),0x147,0,None)==0
            mode_name=c.create_unicode_buffer(256)
            send(get(w,104),0x148,1,mode_name)
            assert mode_name.value=="自动解压",mode_name.value
            click(w,2)
            p.wait(2)
        finally:
            if p.poll() is None:p.kill();p.wait()
        assert z.exists()
    print("T38 partial selection and defaults PASS",flush=True)


def integration():
    winreg.DeleteValue(key,"PermanentDelete")
    settings()
    sample=OUT/"example.zip"
    writezip(sample,[("abc/1.jpg","example")])
    initial=menu(sample)
    assert initial[0][1]==menu_title and not any(v=='NSFWZip.Extract.'+str(n)
        for _,_,v in initial for n in range(8,16))
    assert sum(int(l=="1" and ("重命名解压" in s or s=="自动解压")) for l,s,_ in initial)==5
    import psutil
    before=set(psutil.pids())
    menu(sample,'NSFWZip.Preview.0')
    opened=None
    for _ in range(100):
        time.sleep(.05)
        for pid in set(psutil.pids())-before:
            try:
                candidate=psutil.Process(pid)
                if Path(candidate.exe())!=APP/'NSFW-Zip.exe':continue
            except psutil.Error:continue
            for w in windows(pid):
                if str(sample) in label(w):
                    opened=candidate
                    user.PostMessageW(w,16,0,0)
                    break
            if opened:break
        if opened:break
    assert opened and opened.wait(5)==0
    print("PASS invoking the preview opens the selected archive",flush=True)
    editor(sample)
    shapes={}
    for i in range(16):
        d=fixture('shell'+str(i))
        z=d/'作品.zip'
        writezip(z,[('abc/a/1.jpg','example'),('abc/b/2.jpg','two')])
        verb=['NSFWZipExtract','NSFWZipExtractHere','NSFWZipExtractTo'][i] if i<3 else 'NSFWZip.Extract.'+str(i)
        before=set(psutil.pids())
        menu(z,verb)
        for tick in range(120):
            time.sleep(.04)
            if list(d.rglob('2.jpg')) and list(d.rglob('1.jpg')) and z.exists()==(i<8):break
            if i%8==0:
                for pid in set(psutil.pids())-before:
                    try:
                        if Path(psutil.Process(pid).exe())!=g:continue
                    except psutil.Error:continue
                    for w in windows(pid):
                        if get(w,6366) and str(d) in label(w):
                            assert send(get(w,6366),240,0,None)==int(i==8)
                            box=get(w,104)
                            assert send(box,0x147,0,None)==0
                            send(box,0x14e,1,None)
                            send(w,273,104+65536,box)
                            send(get(w,100),0x14e,c.c_size_t(-1).value,None)
                            put(get(w,100),str(d))
                            click(w)
        else: raise AssertionError((i,list(d.rglob('*'))))
        shapes[i]=sorted(str(p.relative_to(d)) for p in d.rglob('*.jpg'))
        if i>=8:assert shapes[i]==shapes[i-8],shapes
        print("Shell",i,shapes[i],"PASS",flush=True)
    nonarchive=OUT/'text.txt'
    nonarchive.write_text('hi')
    for f in [nonarchive,OUT]:
        assert not any('解压' in b for a,b,v in menu(f))
    winreg.SetValueEx(key,'Lang',0,1,"en")
    names=[s for _,s,_ in menu(sample)]
    assert "Extract and Rename (Flatten) and Permanently Delete Source" in names,names
    assert {"Auto Extract", "Auto Extract and Permanently Delete Source"} <= set(names),names
    winreg.SetValueEx(key,'Lang',0,1,"zh-cn")
    for i,mode in enumerate(MODES):
        d=fixture('forward'+str(i))
        z=d/'作品.zip'
        writezip(z,[('abc/a/1.jpg','example'),('abc/b/2.jpg','two')])
        status=subprocess.run([APP/'NSFW-Zip.exe',mode,z],timeout=8)
        assert status.returncode==0 and z.exists() and sorted(str(p.relative_to(d)) for p in d.rglob('*.jpg'))==shapes[i+3]
    print("T37/38 object filtering, English labels and FM parameters PASS")


def board_ready(p, previous=None):
    return wait_for(p.pid,lambda h:h!=previous and get(h,6500) and
        label(get(h,2)).replace('&','').startswith(('关闭','Close')) and user.IsWindowVisible(get(h,6504)))


def selection(view):
    result=[]
    i=-1
    while True:
        i=send(view,0x100c,i,2)
        if i<0:return result
        result.append(i)


def row_point(view,index):
    # Derive row pitch from the actual control to include system DPI and font.
    header=send(view,0x101f,0,None)
    rect=(c.c_long*4)()
    user.GetWindowRect(header,c.byref(rect))
    top=rect[3]-rect[1]
    user.GetClientRect(view,c.byref(rect))
    pitch=(rect[3]-top)/(send(view,0x1028,0,None)+.5)
    return 20|int(top+(index+.5)*pitch)<<16


def select_row(view,index,mods=0):
    pos=row_point(view,index)
    user.PostMessageW(view,0x201,1|mods,pos)
    user.PostMessageW(view,0x202,mods,pos)
    time.sleep(.06)


def check_popup(p,w,enabled):
    view=get(w,6504)
    user.PostMessageW(w,0x7b,view,-1)
    def is_menu(h):
        cls=c.create_unicode_buffer(64)
        user.GetClassNameW(h,cls,len(cls))
        return cls.value=='#32768'
    popup=wait_for(p.pid,is_menu)
    try:
        menu=send(popup,0x1e1,0,None)
        assert menu and user.GetMenuItemCount(menu)==10
        actual={i for i in range(6510,6518) if user.GetMenuState(menu,i,0)&3==0}
        assert enabled==actual,(enabled,actual)
    finally:
        user.PostMessageW(w,0x1f,0,0)
        time.sleep(.08)


def frozen(w):
    time.sleep(.35)
    values=lambda:tuple(label(get(w,i)) for i in (120,121,123))
    before=values()
    time.sleep(1.25)
    assert values()==before,(before,values())


def switch_prompt(owner,dialog):
    # Interactive check only. Activate a test window and return via Windows'
    # last active popup. Never send mouse or keyboard input to the shell.
    user.CreateWindowExW.restype=c.c_void_p
    cover=user.CreateWindowExW(0,'STATIC','Test switch',0x80000000,-9000,-9000,100,100,None,None,None,None)
    assert cover
    this=c.windll.kernel32.GetCurrentThreadId()
    tid=user.GetWindowThreadProcessId(dialog,None)
    def order():
        result=[]
        @enum
        def collect(h,_):
            if h in (cover,dialog,owner):result.append(h)
            return 1
        user.EnumWindows(collect,0)
        return result
    def activate(expected):
        # SetActiveWindow alone can leave another application in the foreground.
        # Confirm a real switch before judging the relative order of the windows.
        if not user.SetForegroundWindow(expected[0]):
            raise AssertionError('Windows declined the foreground switch')
        end=time.monotonic()+.7
        while time.monotonic()<end:
            if user.GetForegroundWindow()==expected[0] and order()==expected:
                return
            time.sleep(.01)
        raise AssertionError(('foreground',user.GetForegroundWindow(),'order',order(),'expected',expected))
    try:
        assert user.AttachThreadInput(this,tid,True)
        try:
            user.ShowWindow(cover,5)
            for _ in range(2):
                activate([cover,dialog,owner])
                assert user.GetLastActivePopup(owner)==dialog
                activate([dialog,owner,cover])
                assert user.IsWindowVisible(owner) and not user.IsIconic(owner)
        finally:
            user.AttachThreadInput(this,tid,False)
    finally:
        user.DestroyWindow(cover)

def prompt_windows():
    # Exercise the actual DialogBox owner and taskbar styles, including errors
    # posted before the progress window's first normal paint.
    def owner_of(h):
        owner=user.GetWindow(h,4) # GW_OWNER
        assert owner and get(owner,446) and user.IsWindowVisible(owner)
        assert not user.IsWindowEnabled(owner) and not user.IsIconic(owner)
        assert user.GetWindowLongW(owner,-20)&0x40000 # WS_EX_APPWINDOW
        assert not user.GetWindowLongW(owner,-20)&8 # WS_EX_TOPMOST
        assert not user.GetWindowLongW(h,-20)&8
        assert user.GetWindowThreadProcessId(owner,None)==user.GetWindowThreadProcessId(h,None)
        assert user.GetLastActivePopup(owner)==h
        if '--switch' in sys.argv:
            switch_prompt(owner,h)
        return owner
    d=fixture('prompts')
    src=d/'sample.zip'
    target=d/'item.txt'
    writezip(src,[('item.txt','new')])
    target.write_text('old')
    for mode,control in (('--auto',6241),('--rename-merge',6241),('--here',440)):
        if mode=='--rename-merge':(d/'sample').mkdir()
        p=subprocess.Popen([g,mode,src],cwd=d)
        try:
            dlg=wait_for(p.pid,lambda h:get(h,control))
            owner_of(dlg)
            if mode=='--auto':
                put(get(dlg,6248),'invalid?')
                click(dlg,6247)
                warning=wait_for(p.pid,lambda h:get(h,65535) and get(h,20))
                owner_of(warning)
                assert "名称无效" in label(get(warning,65535))
                user.PostMessageW(warning,16,0,0)
                dlg=wait_for(p.pid,lambda h:get(h,control))
                owner_of(dlg)
            user.PostMessageW(dlg,16,0,0)
            assert p.wait(4)!=0 and target.read_text()=='old'
        finally:
            if p.poll() is None:p.kill();p.wait()
    folder=d/'vpatch'
    folder.mkdir()
    archive=d/'VsyncPatch.zip'
    writezip(archive,[('vpatch/inside.txt','new')])
    p=subprocess.Popen([g,'--auto',archive],cwd=d)
    try:
        dlg=wait_for(p.pid,lambda h:get(h,6241))
        assert label(get(dlg,6241)).endswith('vpatch')
        owner_of(dlg)
        user.PostMessageW(dlg,16,0,0)
        assert p.wait(4)!=0 and not any(folder.iterdir())
    finally:
        if p.poll() is None:p.kill();p.wait()
    bad=d/'z.zip'
    bad.write_bytes(b'not a zip')
    p=subprocess.Popen([g,'--auto',bad],cwd=d)
    try:
        msg=wait_for(p.pid,lambda h:get(h,65535) and get(h,20))
        progress=owner_of(msg)
        user.PostMessageW(msg,16,0,0)
        wait_for(p.pid,lambda h:h==progress and user.IsWindowEnabled(h))
        user.PostMessageW(progress,16,0,0)
        assert p.wait(4)!=0
        bad.rename(d/'closed.zip').rename(bad)
    finally:
        if p.poll() is None:p.kill();p.wait()
    # Minimize during actual work. A failed second archive should restore
    # the batch result without forcing successful jobs into the foreground.
    large=d/'many.zip'
    writezip(large,[(f'{i}.tmp','test') for i in range(3000)])
    p=subprocess.Popen([g,'--here',large,bad],cwd=d)
    try:
        w=wait_for(p.pid,lambda h:get(h,6500))
        user.ShowWindowAsync(w,6)
        wait_for(p.pid,lambda h:h==w and user.IsIconic(h))
        w=board_ready(p)
        assert not user.IsIconic(w) and '失败 1' in label(get(w,6501))
        user.PostMessageW(w,16,0,0)
        assert p.wait(4)!=0
        large.rename(d/'released.zip')
    finally:
        if p.poll() is None:p.kill();p.wait()
    for item in d.glob('*.tmp'):item.unlink()
    print('PASS owned non-topmost conflicts, invalid rename, errors, taskbar visibility, close and unlock',flush=True)


def nonbatch_progress():
    d=fixture('nonbatch')
    a=d/'a.zip'
    b=d/'b.zip'
    writezip(a,[('a.txt','first')])
    writezip(b,[('b.txt','last')])
    for args in (['--here',a],['t','*.zip'],['h','-scrcSHA256',a,b]):
        p=subprocess.Popen([g,*args],cwd=d)
        report=False
        end=time.monotonic()+8
        try:
            while p.poll() is None:
                time.sleep(.025)
                assert time.monotonic()<end,(args,[label(w) for w in windows(p.pid)])
                for w in windows(p.pid):
                    assert not get(w,6500) and not get(w,6504),args
                    if not user.IsWindowEnabled(w):continue
                    if args[0]=='t' and get(w,65535) and get(w,2):
                        message=label(get(w,65535))
                        assert '未发现错误' in message and sum(line.endswith(' 2') for line in message.splitlines())==2,message
                        report=True
                        user.PostMessageW(w,16,0,0)
                    if args[0]=='h' and get(w,100) and send(get(w,100),0x1004,0,None)>=3:
                        report=True
                        user.PostMessageW(w,16,0,0)
            assert p.returncode==0 and (args[0]=='--here' or report),args
        finally:
            if p.poll() is None:p.kill();p.wait()
    assert (d/'a.txt').read_text()=='first' and not (d/'b.txt').exists()
    print('PASS single extraction, archive test and hash results without batch controls',flush=True)


def batch_progress():
    d=fixture('progress')
    small=d/'a.zip'
    large=d/'b.zip'
    writezip(small,[('small.txt','ok')])
    writezip(large,[(f'{i:05d}.txt',b'abc'*20) for i in range(14000)])
    p=subprocess.Popen([g,'--here',small,large],cwd=d)
    try:
        w=wait_for(p.pid,lambda h:get(h,6500))
        send(get(w,6500),245,0,None)
        wait_for(p.pid,lambda h:h==w and '/s' in label(get(h,123)) and 'b.zip' in label(get(h,6503)))
        cur=label(get(w,6503))
        assert '本轮' in cur and '当前包' in cur and cur.count('%')==2,cur
        eta=label(get(w,121))
        assert eta.count(':')==2 and '-' not in eta,eta
        send(get(w,446),245,0,None)
        frozen(w)
        counts=label(get(w,6501))
        for _ in range(2):
            send(get(w,6508),245,0,None)
            assert label(get(w,6501))==counts
        send(get(w,446),245,0,None)
        final=board_ready(p)
        assert '完成 2/2' in label(get(final,6501)) and '100%' in label(get(final,6503))
        assert label(get(final,121))=='00:00:00'
        user.PostMessageW(final,16,0,0)
        assert p.wait(4)==0 and len(list(d.glob('*.txt')))==14001
    finally:
        if p.poll() is None:p.kill();p.wait()
    for item in d.glob('*.txt'):item.unlink()
    print('PASS round/current progress, speed, ETA, pause, resume, filter',flush=True)


def final_write(case,mode='--auto',lang='zh-cn'):
    # Hold the conflict dialog open between planning and the final write.
    d=fixture('final-'+case+mode+'-'+lang)
    z=d/'sample.zip'
    root=d/'sample'
    root.mkdir()
    files=[root/(str(i)+'.txt') for i in range(1,5)]
    writezip(z,[(path.name,b'new') for path in files])
    source=z.read_bytes()
    early=case in ('restore','recovery')
    if early:files[0].write_bytes(b'old first')
    target=files[0 if case=='first' else 2]
    target.write_bytes(b'original')
    untouched=root/'keep.txt'
    untouched.write_bytes(b'keep')
    other=d/'second.zip'
    batch=case=='batch'
    if batch:writezip(other,[('other.txt',b'second')])
    winreg.SetValueEx(key,'Lang',0,1,lang)
    isolation.verify()
    p=subprocess.Popen([g,mode,z]+([other] if batch else [])+['--delete'],cwd=d)
    lock=None
    try:
        def conflict(path):
            return wait_for(p.pid,lambda h:get(h,6244) and label(get(h,6241)).endswith(path.name))
        click(conflict(root),6244)
        if early:click(conflict(files[0]),6244)
        prompt=conflict(target)
        if case=='changed':
            target.write_bytes(b'changed after planning')
        elif case=='swapped':
            stamp=target.stat().st_mtime_ns
            external=d/'external.tmp'
            external.write_bytes(b'new-else')
            os.utime(external,ns=(stamp,stamp))
            external.replace(target)
        else:
            lock=c.windll.kernel32.CreateFileW(str(target),0x80000000,0,None,3,0,None)
            assert lock!=-1
        click(prompt,6244)
        if batch:
            progress=board_ready(p)
            summary=label(get(progress,6501))
            assert '完成 1/2' in summary and '失败 1' in summary,summary
            view=get(progress,6504)
            select_row(view,0)
            check_popup(p,progress,{6510,6511,6512,6513,6514,6515,6517})
            pos=row_point(view,0)
            for msg in (513,514,515,514):user.PostMessageW(view,msg,1 if msg!=514 else 0,pos)
            w=wait_for(p.pid,lambda h:label(h)=='任务详情')
            assert not other.exists() and (d/'other.txt').read_bytes()==b'second'
        else:
            w=wait_for(p.pid,lambda h:get(h,65535) and get(h,20))
            progress=user.GetWindow(w,4)
        report=label(get(w,65535))
        user.PostMessageW(w,16,0,0)
        wait_for(p.pid,lambda h:h==progress and user.IsWindowEnabled(h))
        user.PostMessageW(progress,16,0,0)
        assert p.wait(5)!=0
    finally:
        if lock is not None and lock!=-1:c.windll.kernel32.CloseHandle(lock)
        if p.poll() is None:p.kill();p.wait()
        winreg.SetValueEx(key,'Lang',0,1,'zh-cn')
        isolation.verify()
    assert z.read_bytes()==source and untouched.read_bytes()==b'keep'
    assert target.read_bytes()=={'changed':b'changed after planning','swapped':b'new-else'}.get(case,b'original')
    assert str(root) in report and str(target) in report and not files[3].exists(),report
    if case=='recovery':
        backup,=d.glob('.nsfw-*/old-*')
        assert str(backup) in report and backup.read_bytes()==b'old first'
        assert files[0].read_bytes()==b'' and list(backup.parent.iterdir())==[backup]
    else:
        assert not list(d.glob('.nsfw-*'))
    if case=='first':
        assert '未写入文件  0/4' in report and not files[1].exists() and not files[2].exists(),report
    else:
        assert files[1].read_bytes()==b'new' and str(files[1]) in report
        if early:
            assert '仅写入部分文件  1/4' in report,report
            if case=='restore':
                assert files[0].read_bytes()==b'old first' and '已恢复原文件  1' in report
        else:
            assert files[0].read_bytes()==b'new' and str(files[0]) in report
            assert ('Some files were written  2/4' if lang=='en' else '仅写入部分文件  2/4') in report,report
    print('PASS final write',case,mode,lang,flush=True)


def final_writes():
    final_write('first')
    final_write('locked')
    final_write('changed','--rename')
    final_write('swapped','--rename-collapse','en')
    final_write('restore','--rename-merge')
    final_write('batch','--rename-all')


def assignment_timing():
    # Keep the assignment dialog open across two real archive boundaries.
    # The first wait exceeds the speed window, the second checks resumption.
    d=fixture('assignment-timing')
    a,b,z=[d/(s+'.zip') for s in 'ABC']
    for path in (a,b):
        writezip(path,[(f'{path.stem}/{i:05d}.txt',b'item') for i in range(14000)])
    with pyzipper.AESZipFile(z,'w',encryption=pyzipper.WZ_AES) as f:
        f.setpassword(password.encode())
        f.writestr('verified.bin',b'v'*2097152)
    p=subprocess.Popen([g,'--here',a,b,z],cwd=d)
    try:
        w=wait_for(p.pid,lambda h:get(h,6500))
        view=get(w,6504)
        send(get(w,6500),245,0,None)
        def values():
            return tuple(label(get(w,i)) for i in (120,121,123))
        for n,path in enumerate((a,b),1):
            wait_for(p.pid,lambda h:h==w and send(view,0x1004,0,None)==3 and path.name in label(get(w,6503)))
            select_row(view,2)
            click(w,6517)
            dlg=wait_for(p.pid,lambda h:get(h,6312) and '指定密码' in label(h))
            initial=values()[0] or '00:00:00'
            deadline=time.monotonic()+20
            while f'完成 {n}/3' not in label(get(w,6501)):
                assert p.poll() is None and time.monotonic()<deadline
                time.sleep(.05)
            time.sleep(.35)
            before=values()
            elapsed,eta,speed=before
            assert elapsed>initial and '/s' in speed and eta.count(':')==2,before
            time.sleep(5.6 if n==1 else 1.3)
            assert values()==before,(before,values())
            assert not (d/'verified.bin').exists()
            if n==1:
                assert not (d/'B').exists()
                click(dlg,2)
            else:
                choose(dlg,6307,65001)
                put(get(dlg,120),password)
                click(dlg)
        final=board_ready(p)
        assert '完成 3/3' in label(get(final,6501)) and label(get(final,121))=='00:00:00'
        user.PostMessageW(final,16,0,0)
        assert p.wait(4)==0 and (d/'verified.bin').read_bytes()==b'v'*2097152
    finally:
        if p.poll() is None:p.kill();p.wait()
    for path in (a,b):
        for item in (d/path.stem).glob('*.txt'):item.unlink()
    print('PASS assignment timing during extraction, blocked starts, cancel and confirm',flush=True)


def assign_password(p,w,indices,value,cancel=False):
    view=get(w,6504)
    for i,n in enumerate(indices):select_row(view,n,8 if i else 0)
    assert selection(view)==indices,selection(view)
    click(w,6517)
    dlg=wait_for(p.pid,lambda h:get(h,6312) and ('指定密码' in label(h) or 'Assign password' in label(h)))
    assert str(len(indices)) in label(get(dlg,6312))
    assert not user.IsWindowVisible(get(dlg,6310)) and not user.IsWindowVisible(get(dlg,6311))
    choose(dlg,6307,65001)
    put(get(dlg,120),value)
    click(dlg,2 if cancel else 1)
    wait_for(p.pid,lambda h:h==w and user.IsWindowEnabled(w))

def assigned_waiting():
    d=fixture('waiting-passwords')
    files=[d/(s+'.zip') for s in 'ABCD']
    writezip(files[0],[(f'{i:05d}.txt',b'item') for i in range(8000)])
    for i,value in enumerate((other,password,other),1):
        make('waiting'+str(i),str(i)+'.txt',pw=value.encode()).rename(files[i])
    p=subprocess.Popen([g,'--here',*files],cwd=d)
    try:
        w=wait_for(p.pid,lambda h:get(h,6500))
        send(get(w,6500),245,0,None)
        send(get(w,446),245,0,None)
        wait_for(p.pid,lambda h:h==w and send(get(h,6504),0x1004,0,None)==4)
        assign_password(p,w,[2],password)
        send(get(w,446),245,0,None)
        pw=wait_for(p.pid,lambda h:get(h,6312) and 'B.zip' in label(get(h,6312)))
        choose(pw,6307,65001)
        put(get(pw,120),other)
        send(get(pw,6310),245,0,None)
        click(pw)
        final=board_ready(p)
        assert '完成 4/4' in label(get(final,6501))
        user.PostMessageW(final,16,0,0)
        assert p.wait(4)==0 and all((d/(str(n)+'.txt')).read_bytes()==b'payload' for n in range(1,4))
        print('PASS pending assignment overrides and restores Apply to all',flush=True)
    finally:
        if p.poll() is None:p.kill();p.wait()
    for item in d.glob('*.txt'):item.unlink()

def assigned_retry():
    d=fixture('assigned')
    files=[d/(s+'.zip') for s in 'ABCDEF']
    writezip(files[0],[('first.txt','ok')])
    for i,value in enumerate((password,other,password,other,other),1):
        make('group'+str(i),str(i)+'.txt',pw=value.encode()).rename(files[i])
    p=subprocess.Popen([g,'--auto',*files],cwd=d)
    def prompt(i):
        return wait_for(p.pid,lambda h:get(h,6312) and files[i].name in label(get(h,6312)))
    try:
        for i in range(1,6):click(prompt(i),6311)
        w=board_ready(p)
        assert '跳过 5' in label(get(w,6501))
        send(get(w,6508),245,0,None)
        assign_password(p,w,[0,2],password)
        assign_password(p,w,[1,3],other)
        assign_password(p,w,[1],password,True)
        assign_password(p,w,[4],password)
        assign_password(p,w,[4],'')
        send(get(w,6508),245,0,None)
        assign_password(p,w,[4],password) # wrong for E, F stays unassigned
        click(w,6516)
        wrong=prompt(4)
        assert len(label(get(wrong,6312)).splitlines())>=2
        click(wrong,6311)
        normal=prompt(5)
        assert len(label(get(normal,6312)).splitlines())==1
        choose(normal,6307,65001)
        put(get(normal,120),other)
        click(normal)
        w=board_ready(p,w)
        assert '完成 5/6' in label(get(w,6501)),label(get(w,6501))
        click(w,6505)
        retry=prompt(4)
        assert len(label(get(retry,6312)).splitlines())==1
        choose(retry,6307,65001)
        put(get(retry,120),other)
        click(retry)
        w=board_ready(p,w)
        assert '完成 6/6' in label(get(w,6501))
        user.PostMessageW(w,16,0,0)
        assert p.wait(4)==0 and all((d/(str(n)+'.txt')).read_bytes()==b'payload' for n in range(1,6))
        assert not vault.exists()
        print('PASS grouped assignments, filter, clear, cancel, incorrect and unassigned retry',flush=True)
    finally:
        if p.poll() is None:p.kill();p.wait()

def selective_retry():
    d=fixture('selective')
    files=[d/(s+'.zip') for s in ('A','B','C','D','E')]
    writezip(files[0],[('first.txt','ok')])
    for i in (1,3):files[i].write_bytes(b'invalid')
    make('locked-C','secret.txt',pw=password.encode()).rename(files[2])
    writezip(files[4],[('existing.txt','new')])
    existing=d/'existing.txt'
    existing.write_text('old')
    p=subprocess.Popen([g,'--auto',*files],cwd=d)
    try:
        pw=wait_for(p.pid,lambda h:get(h,6311))
        assert label(get(pw,6310))=="全部应用"
        progress=wait_for(p.pid,lambda h:get(h,6500))
        frozen(progress)
        assert '当前包' in label(get(progress,6503)),label(get(progress,6503))
        click(pw,6311)
        conflict=wait_for(p.pid,lambda h:get(h,6245))
        frozen(progress)
        click(conflict,6245)
        w=board_ready(p)
        msg=label(get(w,6501))
        assert all(t in msg for t in ('完成 1/5','失败 2','跳过 2')) and '删除失败' not in msg,msg
        view=get(w,6504)
        assert selection(view)==[1]
        assert not user.GetWindowLongW(view,-16)&4 # LVS_SINGLESEL
        check_popup(p,w,{6510,6512,6514,6515,6516,6517})
        select_row(view,0)
        assert selection(view)==[0],selection(view)
        check_popup(p,w,{6510,6511,6512,6513,6516})
        select_row(view,1,4)  # Shift
        assert selection(view)==[0,1],selection(view)
        select_row(view,3,8)  # Ctrl
        assert selection(view)==[0,1,3],selection(view)
        send(get(w,6508),245,0,None)
        assert selection(view)==[0,2],selection(view)
        send(get(w,6508),245,0,None)
        assert selection(view)==[1,3],selection(view)
        check_popup(p,w,{6512,6514,6515,6516,6517})
        for i in (1,3):writezip(files[i],[(str(i)+'.txt','fixed')])
        writezip(files[0],[('never.txt','no')])
        click(w,6515)
        w=board_ready(p,w)
        msg=label(get(w,6501))
        assert '完成 3/5' in msg and '跳过 2' in msg,msg
        assert not (d/'never.txt').exists() and all((d/(str(i)+'.txt')).exists() for i in (1,3))
        click(w,6516)
        pw=wait_for(p.pid,lambda h:get(h,6311))
        assert label(get(pw,6310))=="全部应用"
        progress=wait_for(p.pid,lambda h:get(h,6500))
        time.sleep(.3)
        assert label(get(progress,120))=='00:00:00'
        assert label(get(progress,123))=='—'
        choose(pw,6307,65001)
        put(get(pw,120),password)
        click(pw)
        w=board_ready(p,w)
        msg=label(get(w,6501))
        assert '完成 4/5' in msg and '跳过 1' in msg,msg
        assert (d/'secret.txt').is_file() and existing.read_text()=='old'
        check_popup(p,w,{6510,6512,6514,6515,6517})
        existing.unlink()
        click(w,6505)
        w=board_ready(p,w)
        assert '完成 5/5' in label(get(w,6501))
        user.PostMessageW(w,16,0,0)
        assert p.wait(4)==0 and existing.read_text()=='new'
    finally:
        if p.poll() is None:p.kill();p.wait()
    print('PASS selection, popup, filtered retry, password-only retry and modal waits',flush=True)


def batch_board():
    d=fixture('board')
    good=d/'A-good.zip'
    bad=d/'B-invalid.zip'
    writezip(good,[('a.txt','first')])
    bad.write_bytes(b'invalid')
    locked=make('C-board','board-secret.txt',pw=password.encode())
    locked=locked.rename(d/locked.name)
    p=subprocess.Popen([g,'--here',good,bad,locked,'--delete'],cwd=d)
    end=time.monotonic()+15
    retry=False
    prompts=set()
    try:
        while p.poll() is None:
            time.sleep(.04)
            assert time.monotonic()<end,[(label(w),label(get(w,6501)),label(get(w,2))) for w in windows(p.pid)]
            for w in windows(p.pid):
                if not user.IsWindowEnabled(w): continue
                if get(w,6305) and get(w,120) and (w,retry) not in prompts:
                    prompts.add((w,retry))
                    if retry:
                        choose(w,6307,65001)
                        put(get(w,120),password)
                        click(w)
                    else:
                        click(w,6311)
                if not get(w,6500) or '关闭' not in label(get(w,2)): continue
                if not user.IsWindowVisible(get(w,6504)): continue
                counts=label(get(w,6501))
                view=get(w,6504)
                check=get(w,6508)
                if not retry:
                    assert send(view,0x1004,0,None)==3,counts
                    assert send(view,0x100c,-1,2)==1
                    for expected in (2,3,2):
                        send(check,245,0,None)
                        assert send(view,0x1004,0,None)==expected,label(get(w,6509))
                        assert send(view,0x100c,-1,2)==int(expected==3)
                        assert label(get(w,6501))==counts
                    send(get(w,6500),245,0,None)
                    assert not user.IsWindowVisible(view)
                    send(get(w,6500),245,0,None)
                    assert user.IsWindowVisible(view) and send(view,0x1004,0,None)==2
                    assert '完成 1/3' in counts and '失败 1' in counts and '跳过 1' in counts,counts
                    assert not good.exists() and bad.exists() and locked.exists()
                    writezip(bad,[('b.txt','second')])
                    writezip(good,[('never.txt','do not process twice')])
                    retry=True
                    click(w,6505)
                elif '完成 3/3' in counts:
                    assert send(check,240,0,None)==1 and send(view,0x1004,0,None)==0
                    assert label(get(w,6509))=='暂无异常任务'
                    send(check,245,0,None)
                    assert send(view,0x1004,0,None)==3
                    user.PostMessageW(w,16,0,0)
    finally:
        if p.poll() is None: p.kill();p.wait()
    assert p.returncode==0 and retry and len(prompts)==2,(p.returncode,retry,len(prompts))
    assert good.exists() and not bad.exists() and not locked.exists()
    assert (d/'b.txt').is_file() and (d/'board-secret.txt').is_file() and not (d/'never.txt').exists()
    print('PASS live filter, selection, batch details, password skip, repair, selective retry and source deletion',flush=True)

def batch_removal():
    d=fixture('batch-volumes')
    vols=split(d)
    held=d/'a.zip'
    writezip(held,[('a.txt','first')])
    with held.open('rb'):
        p=subprocess.Popen([g,'--here',held,*vols,'--delete'],cwd=d)
        end=time.monotonic()+9
        checked=filtered=False
        try:
            while p.poll() is None:
                assert time.monotonic()<end
                time.sleep(.05)
                for w in windows(p.pid):
                    if not get(w,6500): continue
                    if '关闭' not in label(get(w,2)):
                        if not filtered:
                            send(get(w,6500),245,0,None)
                            send(get(w,6508),245,0,None)
                            assert send(get(w,6504),0x1004,0,None)==0
                            filtered=True
                        continue
                    if not user.IsWindowVisible(get(w,6504)): continue
                    summary=label(get(w,6501))
                    assert '完成 2/2' in summary and '失败 0' in summary,summary
                    assert '删除失败 1' in summary,summary
                    assert filtered and send(get(w,6504),0x1004,0,None)==1
                    send(get(w,6508),245,0,None)
                    assert send(get(w,6504),0x1004,0,None)==2
                    assert not user.IsWindowEnabled(get(w,6505))
                    assert user.IsWindowEnabled(get(w,6507))
                    assert user.IsWindowEnabled(get(w,6506))
                    checked=True
                    user.PostMessageW(w,16,0,0)
        finally:
            if p.poll() is None: p.kill();p.wait()
    assert checked and p.returncode and held.exists() and (d/'a.txt').is_file()
    assert not any(v.exists() for v in vols)
    assert (d/'set.bin').read_bytes()==(d/'set.original').read_bytes()
    print('PASS single row per volume group, deletion-only failure excludes retry',flush=True)


def issue_actions(log,lang):
    # Fault build only. Folder and clipboard actions go to the private log.
    winreg.SetValueEx(key,'Lang',0,winreg.REG_SZ,lang)
    isolation.verify()
    switch('OpenOutput',0)
    switch('PermanentDelete',1)
    switch('BatchSound',0)
    d=fixture('issues-'+lang)
    dest=d/'output'
    dest.mkdir()
    good,skip,bad,kept=[d/name for name in ('a.zip','b.zip','c.zip','hold-back-d.zip')]
    writezip(good,[('a.txt','first')])
    writezip(skip,[('b.txt','second')])
    bad.write_bytes(b'invalid')
    writezip(kept,[('d.txt','last')])
    (dest/'b.txt').write_text('keep')
    def trace(w,cmd):
        send(w,273,cmd,None)
        text=log.read_text('utf-16le')
        log.unlink()
        return text
    p=subprocess.Popen([g,'--auto',good,skip,bad,kept,'--output',dest,'--delete'],cwd=d)
    try:
        conflict=wait_for(p.pid,lambda h:get(h,6245))
        click(conflict,6245)
        w=board_ready(p)
        view=get(w,6504)
        texts=tuple(label(get(w,i)) for i in (6508,6507,6506,6505))
        expected=('仅显示异常任务','复制异常列表','打开源包所在文件夹','重试失败和跳过项') if lang=='zh-cn' else (
            'Show only tasks with issues','Copy issue list','Open source folder','Retry failed / skipped')
        assert texts==expected,texts
        summary=label(get(w,6501))
        assert send(view,0x1004,0,None)==4
        report=trace(w,6507)
        assert str(good) not in report and all(str(z) in report for z in (skip,bad,kept)),report
        send(get(w,6508),245,0,None)
        assert send(view,0x1004,0,None)==3 and trace(w,6507)==report
        select_row(view,2)
        assert Path(trace(w,6506).strip())==d
        assert Path(trace(w,6511).strip())==dest
        assert Path(trace(w,6510).strip())==d and label(get(w,6501))==summary
        (dest/'b.txt').unlink()
        writezip(bad,[('c.txt','fixed')])
        writezip(kept,[('unexpected.txt','do not re-extract')])
        click(w,6505)
        w=board_ready(p,w)
        assert send(get(w,6504),0x1004,0,None)==1 and not user.IsWindowEnabled(get(w,6505))
        assert (dest/'b.txt').read_text()=='second' and (dest/'c.txt').read_text()=='fixed'
        assert kept.exists() and not (dest/'unexpected.txt').exists()
        remaining=trace(w,6507)
        assert str(kept) in remaining and all(str(z) not in remaining for z in (good,skip,bad))
        user.PostMessageW(w,16,0,0)
        p.wait(4)
        print('PASS',lang,'issue labels, filter, copy, source/output folders and retry scope',flush=True)
    finally:
        if p.poll() is None:p.kill();p.wait()
        winreg.SetValueEx(key,'Lang',0,winreg.REG_SZ,'zh-cn')
        isolation.verify()


def task_actions(log):
    switch('OpenOutput',0)
    switch('PermanentDelete',1)
    switch('BatchSound',1)
    def lines():
        return log.read_text('utf-16le').splitlines() if log.exists() else []
    d=fixture('hundred')
    paths=[d/(('hold-back-' if i<3 else 'ok-')+str(i)+'.zip') for i in range(100)]
    for z in paths:writezip(z,[(z.stem+'.bin','ok')])
    p=subprocess.Popen([g,'--here',*paths,'--delete'],cwd=d)
    try:
        w=board_ready(p)
        msg=label(get(w,6501))
        assert all(s in msg for s in ('完成 100/100','失败 0','跳过 0','删除失败 3')),msg
        send(get(w,6508),245,0,None)
        assert send(get(w,6504),0x1004,0,None)==3
        assert not user.IsWindowEnabled(get(w,6505))
        assert set(d.glob('*.zip'))==set(paths[:3]) and len(list(d.glob('*.bin')))==100
        assert lines()==['sound']
        user.PostMessageW(w,16,0,0)
        p.wait(4)
    finally:
        if p.poll() is None:p.kill();p.wait()
    log.unlink()
    for mode,common in (('--here',False),('--auto',True),('--rename',False)):
        d=fixture('task-paths'+mode)
        dest=d/'out' if common else d
        dest.mkdir(exist_ok=True)
        single=d/'a.zip'
        grouped=d/'b.zip'
        invalid=d/'c.zip'
        writezip(single,[('one.txt','abc')])
        writezip(grouped,[('old/sub/image.jpg','ok')])
        invalid.write_bytes(b'broken')
        if common:(dest/'one.txt').write_text('keep')
        p=subprocess.Popen([g,mode,single,grouped,invalid]+(['--output',dest] if common else []),cwd=d)
        try:
            if common:
                dialog=wait_for(p.pid,lambda h:get(h,6246))
                click(dialog,6246)
            w=board_ready(p)
            view=get(w,6504)
            assert lines()==['sound']
            send(w,273,6514,None)
            assert len(lines())>1
            log.unlink()
            if mode=='--here':
                # The fault build intercepts the clipboard. Assignment markers
                # belong only to the live UI, not the copied issue list.
                send(w,273,6507,None)
                report=lines()
                assert report and any(invalid.name in line for line in report)
                log.unlink()
                assign_password(p,w,[2],password)
                send(w,273,6507,None)
                assert lines()==report
                log.unlink()
                assign_password(p,w,[2],'')
            for i,src,target in ((0,single,dest/('one (1).txt' if common else 'one.txt')),
                                 (1,grouped,dest/('b' if mode=='--rename' else 'old'))):
                select_row(view,i)
                for cmd in range(6510,6514):send(w,273,cmd,None)
                assert target.exists(),target
                expected=[src.parent,target.parent if target.is_file() else target,src,target]
                assert list(map(Path,lines()))==expected,(mode,lines(),expected)
                log.unlink()
            writezip(invalid,[('final.txt','ok')])
            click(w,6505)
            w=board_ready(p,w)
            assert lines()==['sound']
            user.PostMessageW(w,16,0,0)
            assert p.wait(4)==0
            log.unlink()
        finally:
            if p.poll() is None:p.kill();p.wait()
    d=fixture('cancel-no-sound')
    z=d/'a.zip'
    writezip(z,[('existing','data')])
    (d/'existing').write_text('keep')
    other=d/'b.zip'
    writezip(other,[('pending','data')])
    p=subprocess.Popen([g,'--auto',z,other],cwd=d)
    try:
        click(wait_for(p.pid,lambda h:get(h,6241)),2)
        deadline=time.monotonic()+5
        while p.poll() is None and time.monotonic()<deadline:
            for h in windows(p.pid):
                if get(h,2) and '关闭' in label(get(h,2)):user.PostMessageW(h,16,0,0)
            time.sleep(.05)
        assert p.poll() is not None and not lines() and (d/'existing').read_text()=='keep'
    finally:
        if p.poll() is None:p.kill();p.wait()
    switch('BatchSound',0)
    print('PASS removal count, source/output/error actions, completion and cancellation sound calls',flush=True)


def shell_deletion():
    import psutil
    assert sys.argv[1:]==['--faults']
    d=fixture('no_bin_shell')
    z=d/'example.zip'
    writezip(z,[('a.txt','new')])
    def level(ids):
        return struct.pack('<II80s',sum(1<<n for n in ids),len(ids),bytes(ids))
    layout=level(list(range(28)))+level([i for i in range(28) if i!=26])
    winreg.SetValueEx(key,'MenuLayout1',0,winreg.REG_BINARY,layout)
    switch('PermanentDelete',0)
    winreg.SetValueEx(key,'Lang',0,1,'en')
    isolation.verify()
    assert sum('Move Source to Recycle Bin' in s for _,s,_ in menu(z))==16
    winreg.SetValueEx(key,'Lang',0,1,'zh-cn')
    isolation.verify()
    # Pause the real shell DLL between constructing the menu and invoking Auto Extract.
    with subprocess.Popen([probe,shell,z,'NSFWZip.Extract.11','--wait-before-invoke'],
                          stdin=subprocess.PIPE,stdout=subprocess.PIPE) as proc:
        try:
            captions=[]
            for line in proc.stdout:
                if line.strip()==b'READY':break
                captions.append(line.decode('utf8'))
            else:raise AssertionError('Shell probe exited before invocation')
            assert sum('自动解压并将源文件移至回收站' in s for s in captions)==2
            switch('PermanentDelete',1)
            isolation.verify()
            proc.communicate(b'1',timeout=8)
            assert not proc.returncode
        finally:
            if proc.poll() is None:proc.kill()
    for _ in range(60):
        for child in psutil.process_iter(['exe']):
            if child.info['exe'] and Path(child.info['exe'])==g:break
        else:
            time.sleep(.04)
            continue
        break
    else:raise AssertionError('Expected the private extraction process')
    try:
        report=wait_for(child.pid,lambda h:get(h,65535) and get(h,20))
        assert '回收站不可用' in label(get(report,65535))
        assert z.exists() and (d/'a.txt').read_bytes()==b'new'
        user.PostMessageW(report,16,0,0)
        child.wait(5)
    finally:
        if child.is_running():child.kill();child.wait(4)
    winreg.DeleteValue(key,'MenuLayout1')
    isolation.verify()
    print('PASS quick action honors the open menu after the preference changes',flush=True)

def deletion_mode():
    # The fault build blocks recycling under no_bin. No real Recycle Bin operations.
    assert sys.argv[1:]==['--faults']
    d=fixture('no_bin_mode')
    a,b,retry=[d/(s+'.zip') for s in 'abc']
    for initial in (0,1):
        switch('PermanentDelete',initial)
        isolation.verify()
        writezip(a,[('a.txt','new')])
        writezip(b,[('b.txt','new')])
        retry.write_bytes(b'broken')
        (d/'a.txt').write_bytes(b'old')
        p=subprocess.Popen([g,'--auto',a,b,retry,'--delete'],cwd=d)
        try:
            prompt=wait_for(p.pid,lambda h:get(h,6241))
            switch('PermanentDelete',1-initial)
            isolation.verify()
            click(prompt,6244)
            w=board_ready(p)
            assert a.exists()==b.exists()==(not initial)
            assert '失败 1' in label(get(w,6501))
            writezip(retry,[('c.txt','new')])
            click(w,6505)
            w=board_ready(p,w)
            assert '完成 3/3' in label(get(w,6501))
            assert retry.exists()==(not initial)
            assert not user.IsWindowEnabled(get(w,6505))
            user.PostMessageW(w,16,0,0)
            p.wait(4)
        finally:
            if p.poll() is None:p.kill();p.wait()
        for n in 'abc':
            out=d/(n+'.txt')
            assert out.read_bytes()==b'new'
            out.unlink()
        for lang,word in [('en','Recycle Bin' if initial else 'Permanently delete'),
                          ('zh-cn','移至回收站' if initial else '永久删除')]:
            winreg.SetValueEx(key,'Lang',0,1,lang)
            isolation.verify()
            dest=d/('out'+str(initial))
            writezip(a,[('next.txt','next')])
            p=subprocess.Popen([g,'x','-ad','-o'+str(dest),a],cwd=d)
            try:
                w=wait_for(p.pid,lambda h:get(h,6366))
                assert word in label(get(w,6366)),label(get(w,6366))
                if lang=='en':
                    click(w,2)
                    p.wait(4)
                    assert a.exists() and not dest.exists()
                    continue
                send(get(w,6366),245,0,None)
                switch('PermanentDelete',initial)
                isolation.verify()
                click(w)
                if initial:
                    report=wait_for(p.pid,lambda h:get(h,65535) and get(h,20))
                    assert '回收站不可用' in label(get(report,65535))
                    user.PostMessageW(report,16,0,0)
                p.wait(4)
                assert a.exists()==bool(initial) and next(dest.rglob('next.txt')).read_bytes()==b'next'
            finally:
                if p.poll() is None:p.kill();p.wait()
                isolation.verify()
    switch('PermanentDelete',1)
    isolation.verify()
    print('PASS fixed deletion mode during conflicts and retries, next dialog in both languages',flush=True)

def faults():
    final_write('recovery')
    shell_deletion()
    deletion_mode()
    log=OUT/'open.log'
    os.environ['NSFW_TEST_LOG']=str(log)
    for lang in ('zh-cn','en'):issue_actions(log,lang)
    task_actions(log)
    d=fixture('partial_failure')
    vols=split(d)
    messages=execute(['--here',*vols,'--delete'],False)
    assert not vols[0].exists() and vols[1].exists() and vols[2].exists() and (d/'set.bin').read_bytes()==(d/'set.original').read_bytes()
    report="\n".join(messages)
    assert '已删除  '+str(vols[0]) in report
    assert all('保留  '+str(v) in report for v in vols[1:])
    print("T34 partial failure PASS")
    for n in ['full_disk','no_bin']:
        if n=='no_bin':switch('PermanentDelete',0)
        d=fixture(n)
        z=d/'x.zip'
        writezip(z,[('foo','foo')])
        result=execute(['--auto',z,'--delete'],False)
        assert z.exists() and (d/'foo').exists()==(n=='no_bin')
        assert ('回收站不可用' if n=='no_bin' else '磁盘空间不足') in str(result)
        print(n,'PASS')
    for i,mode in enumerate(['--auto','--rename','--here','--here','--to','--rename','--rename','--rename','--auto']):
        if i==1:switch("OpenOutput",1)
        d=fixture('case'+str(i))
        z=d/'a.zip'
        paths=[z]
        writezip(z,[('a.txt' if i in (3,8) else 'old/a.txt','content')])
        if i in (5,6,7):
            other=d/'b.zip' if i==5 else fixture('other'+str(i))/'b.zip'
            writezip(other,[('old/b.txt','more')])
            paths.append(other)
        execute([mode,*paths]+(['--output',d/'explicit'] if i==7 else []))
        lines=[Path(s) for s in log.read_text('utf-16le').splitlines()] if log.exists() else []
        expected=[[],[d/'a'],[d/'old'],[d],[d/'a'],[d],[],[d/'explicit'],[d]][i]
        assert lines==expected,(mode,lines,expected)
        if log.exists():log.unlink()
        print('T35',i,mode,'PASS')


if __name__=="__main__":
    try:
        start()
        if sys.argv[1:]==["--faults"]:
            faults()
        else:
            prompt_windows()
            if '--switch' in sys.argv:sys.exit(0)
            nonbatch_progress()
            batch_progress()
            assignment_timing()
            selective_retry()
            assigned_retry()
            assigned_waiting()
            if '--board' in sys.argv:sys.exit(0)
            batch_board()
            batch_removal()
            final_writes()
            outputs()
            volumes()
            safety()
            password_and_dialog()
            integration()
    finally:
        reset()
