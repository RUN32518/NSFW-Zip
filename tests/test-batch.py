"""Windows integration tests for phase 5. Run scripts/test-batch.ps1 in a test account.
Only synthetic inputs under build/ are deleted. Close NSFW-Zip before testing.
The real shell extension and file associations are never registered here.
"""
import runpy,os,threading
from pathlib import Path
globals().update({k:v for k,v in runpy.run_path(str(Path(__file__).with_name("test-credentials.py"))).items() if not k.startswith('__')})
g=APP/'NSFW-ZipG.exe'
probe=ROOT/'build'/('shell-layout-portable.exe' if isolated else 'shell-layout.exe')
menu_title='NSFW-Zip Portable' if isolated else 'NSFW-Zip'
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
    restore(key,prev,'MenuLayout1 OpenOutput PermanentDelete FileCP PreviewUncertain PasswordCP CleanMetadata Lang'.split())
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

def open_page(index):
    p=subprocess.Popen([APP/"NSFW-Zip.exe",OUT])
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
            assert len([a for a,b,vv in both if a==l and '并删除' in b])==8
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
        send(get(v,6360),245,0,None)
        send(get(v,6362),0x14e,1,None)
        send(v,273,6362+65536,get(v,6362))
    except:
        finish(p,main,sheet,False)
        raise
    finish(p,main,sheet,True)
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
    assert initial[0][1]==menu_title and not any("并删除" in s for _,s,_ in initial)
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
    assert "Extract and Rename (Flatten) and Delete" in names,names
    assert {"Auto Extract", "Auto Extract and Delete"} <= set(names),names
    winreg.SetValueEx(key,'Lang',0,1,"zh-cn")
    for i,mode in enumerate(MODES):
        d=fixture('forward'+str(i))
        z=d/'作品.zip'
        writezip(z,[('abc/a/1.jpg','example'),('abc/b/2.jpg','two')])
        status=subprocess.run([APP/'NSFW-Zip.exe',mode,z],timeout=8)
        assert status.returncode==0 and z.exists() and sorted(str(p.relative_to(d)) for p in d.rglob('*.jpg'))==shapes[i+3]
    print("T37/38 object filtering, English labels and FM parameters PASS")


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
                    assert '暂无' in label(get(w,6509))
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


def faults():
    log=OUT/'open.log'
    os.environ['NSFW_TEST_LOG']=str(log)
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
            batch_board()
            batch_removal()
            outputs()
            volumes()
            safety()
            password_and_dialog()
            integration()
    finally:
        reset()
