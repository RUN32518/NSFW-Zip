"""Native UI tests. Use scripts/test-desktop-tools.ps1, never a real HKCU."""
import runpy
import os
from pathlib import Path
os.environ['NSFW_TEST_PORTABLE']='1'
globals().update({k:v for k,v in runpy.run_path(str(Path(__file__).with_name('test-batch.py'))).items() if not k.startswith('__')})
engine=isolation.local(sys.argv[1])
lab=engine.parents[5]
isolation.require(lab.parent==isolation.BUILD and lab.name.startswith('desktop-tools-') and
                  engine==lab/'CPP/7zip/UI/FileManager/x64/NSFW-Zip.exe' and
                  isolation.digest(engine)==os.environ.get('NSFW_TRANSFER_ENGINE','').lower(),
                  'Run scripts/test-desktop-tools.ps1')
if not all(t.encode('utf-16le') in engine.read_bytes() for t in ['NSFW_TEST_HIVE','NSFW-Zip-TransferLab','.test-vault']):
    raise RuntimeError('Missing private hive or test product identity')
desktop=Path(shutil.copytree(APP,OUT/'installed',ignore=shutil.ignore_patterns('Config')))
shutil.copy2(engine,desktop/'NSFW-Zip.exe')
os.environ['NSFW_TEST_HIVE']=str(OUT/'installed.dat')
hive=isolation.open_hive(OUT/'installed.dat')
second=winreg.CreateKey(hive.value,r'Software\NSFW-Zip-TransferLab')
winreg.SetValueEx(second,'Lang',0,winreg.REG_SZ,'zh-cn')
user.SetProcessDPIAware()

def wait(fn):
    for _ in range(100):
        value=fn()
        if value: return value
        time.sleep(.04)
    raise AssertionError(fn)

def stop(p,main):
    if main: user.PostMessageW(main,16,0,0)
    try: p.wait(3)
    finally:
        if p.poll() is None: p.kill();p.wait()
    assert not p.returncode

def edit(dialog):
    controls=[]
    @enum
    def child(w,_):
        name=c.create_unicode_buffer(100)
        user.GetClassNameW(w,name,100)
        if name.value=='Edit' and user.IsWindowVisible(w): controls.append(w)
        return 1
    user.EnumChildWindows(dialog,child,0)
    return controls[-1] if controls else None

def transfer(app,command,path=None,expect='yes'):
    isolation.verify()
    p=subprocess.Popen([app/'NSFW-Zip.exe',OUT])
    main=None
    try:
        main=wait_for(p.pid,lambda w:str(OUT) in label(w))
        time.sleep(.15)
        click(main,900)
        sheet=wait_for(p.pid,lambda w:w!=main and 'NSFW-Zip' in label(w))
        time.sleep(.10)
        assert send(sheet,0x400+101,9,None)
        time.sleep(.09)
        v=page(sheet,6423)
        click(v,command)
        if path:
            d=wait_for(p.pid,lambda w:w not in (sheet,main) and edit(w))
            time.sleep(.17)
            put(edit(d),path)
            assert label(edit(d))==str(path)
            click(d)
        def alert():
            return wait_for(p.pid,lambda w:label(w)=='NSFW-Zip' and get(w,65535))
        a=alert()
        if expect in ('yes','no','fault'):
            assert get(a,6) and get(a,7),label(get(a,65535))
            user.PostMessageW(get(a,7 if expect=='no' else 6),245,0,0)
            wait(lambda:not user.IsWindow(a))
            if expect=='fault':
                a=alert()
                assert '原设置已保留' in label(get(a,65535))
                user.PostMessageW(a,16,0,0)
        else:
            assert expect in label(get(a,65535)),label(get(a,65535))
            user.PostMessageW(a,16,0,0)
        if expect!='yes':
            wait(lambda:user.IsWindowEnabled(sheet))
            click(sheet,2)
        wait(lambda:not user.IsWindow(sheet))
    finally:
        stop(p,main)
        isolation.verify()

def transfer_suite():
    start()
    switch('PermanentDelete',0)
    def level(ids,sub=False):
        order=ids+[n for n in range(28) if n not in ids and not(sub and n==26)]
        return struct.pack('<II80s',sum(1<<n for n in ids if n!=254),len(order),bytes(order))
    layout=level([26,254,27,4])+level([3,254,5],True)
    winreg.SetValueEx(key,'MenuLayout1',0,3,layout)
    for name,value in dict(FileCP=932,PasswordCP=936,MenuPreviewLimit=17,MenuPreviewTree=0,
                           ThumbnailSize=128,UseHoneyview=0,BatchSound=1,PreviewUncertain=1,OpenOutput=1,
                           ArchiveKeys=0x84228421).items():
        switch(name,value)
    viewer=fixture('viewer')/'Honeyview.exe'
    viewer.write_bytes(b'fixture only')
    switch('UseHoneyview',1)
    winreg.SetValueEx(key,'ImageViewerPath',0,winreg.REG_SZ,str(viewer))
    options=winreg.CreateKey(key,'Options')
    winreg.SetValueEx(options,'MenuIcons',0,4,1)
    winreg.SetValueEx(ex,'OverwriteMode',0,4,3)
    vault.write_bytes(os.urandom(60))
    token=vault.read_bytes()
    sentinel='do-not-transfer'
    for k in [key,second]:
        winreg.SetValueEx(k,'Unknown',0,1,sentinel)
        winreg.SetValueEx(winreg.CreateKey(k,'Extraction'),'PathHistory',0,1,sentinel)
    def state(k):
        return [{n:v for n,v in snapshot(t).items() if n not in ['Lang','Unknown','PathHistory']}
                for t in [k,winreg.CreateKey(k,'Options'),winreg.CreateKey(k,'Extraction')]]
    def registrations():
        items=[]
        for h in [test_hive,hive]:
            with winreg.CreateKey(h.value,r'Software\Classes') as classes:
                items.append(winreg.QueryInfoKey(classes))
        return items
    before=registrations()
    origin=state(key)
    a,b=OUT/'portable.nszcfg',OUT/'desktop.nszcfg'
    transfer(APP,6423,a,'已导出')
    data=a.read_bytes()
    assert data.startswith(b'NSFW-Zip\x02\0\0\0') and token not in data and sentinel.encode('utf-16le') not in data
    empty=state(second)
    transfer(desktop,6424,a,'no')
    assert state(second)==empty
    os.environ['NSFW_FAIL_WRITE']='1'
    transfer(desktop,6424,a,'fault')
    os.environ.pop('NSFW_FAIL_WRITE')
    assert state(second)==empty
    transfer(desktop,6424,a)
    assert state(second)==origin,(state(second),origin)
    transfer(desktop,6423,b,'已导出')
    assert b.read_bytes()==data
    transfer(APP,6425,None,'no')
    assert state(key)==origin
    transfer(APP,6425)
    assert state(key)==empty
    transfer(APP,6424,b)
    assert state(key)==origin
    print('PASS settings both directions, restart, rollback, cancel, reset',flush=True)
    bad=OUT/'bad.nszcfg'
    def checked(payload):
        buf=c.create_string_buffer(8)
        assert not c.windll.shlwapi.HashData(payload,len(payload),buf,8)
        return payload+buf.raw
    header=data[:16]
    chunks=[]
    pos=16
    while pos<len(data)-8:
        length=struct.unpack_from('<I',data,pos)[0]
        chunks.append(data[pos:pos+4+length])
        pos+=length+4
    def change(index,raw):
        copy=chunks[:]
        copy[index]=struct.pack('<I',len(raw))+raw
        return checked(header+b''.join(copy))
    assert len(chunks)==25
    old=OUT/'v1.nszcfg'
    old.write_bytes(checked(data[:8]+struct.pack('<II',1,24)+b''.join(chunks[:24])))
    transfer(APP,6424,old)
    legacy=state(key)
    assert 'ArchiveKeys' not in legacy[0]
    legacy[0]['ArchiveKeys']=origin[0]['ArchiveKeys']
    assert legacy==origin
    transfer(APP,6424,b)
    assert state(key)==origin
    print('PASS v1 import and v2 shortcut round trip',flush=True)
    for content,error in [
        (data[:-1],'损坏'),(checked(data[:8]+b'\3'+data[9:-8]),'版本'),
        (change(24,struct.pack('<I',0x04268426)),'无效'),
        (change(24,struct.pack('<I',0x04288fff)),'无效'),
        (checked(header+b''.join(chunks[:-1])),'损坏'),
        (change(19,struct.pack('<I',31)),'无效'),(change(16,struct.pack('<I',12345)),'无效'),
        (change(0,b'\0'*176),'无效'),(change(23,'..\\Honeyview.exe\0'.encode('utf-16le')),'Honeyview'),
        (change(23,(str(OUT/'Honeyview.exe')+'\0').encode('utf-16le')),'Honeyview')]:
        bad.write_bytes(content)
        transfer(APP,6424,bad,error)
        assert state(key)==origin
    assert before==registrations() and vault.read_bytes()==token
    for k in [key,second]:
        assert snapshot(k)['Unknown'][0]==sentinel
        assert snapshot(winreg.OpenKey(k,'Extraction'))['PathHistory'][0]==sentinel
    print('PASS invalid version, damaged/missing data, menu, ranges, viewer, exclusions',flush=True)

def page_suite():
    # Only the test product and its private hive can exercise injected write errors.
    panel=winreg.CreateKey(second,'FM')
    extraction=winreg.CreateKey(second,'Extraction')
    viewer=fixture('page-viewer')/'Honeyview.exe'
    viewer.write_bytes(b'fixture only')
    def state():
        groups=[(second,'BatchSound OpenOutput PermanentDelete CleanMetadata ImageViewerPath UseHoneyview '
                        'MenuPreviewLimit MenuPreviewTree ArchiveKeys FileCP PasswordCP PreviewUncertain'),
                (panel,'ShowDots ShowRealFileIcons FullRow ShowGrid SingleClick AlternativeSelection ShowSystemMenu'),
                (extraction,'MemLimit')]
        return {n:v for k,names in groups for n,v in snapshot(k).items() if n in names.split()}
    def apply(index,failure='',invalid=False):
        if failure:os.environ['NSFW_FAIL_WRITE']=failure
        try:p,main,sheet=open_page(index,desktop)
        finally:os.environ.pop('NSFW_FAIL_WRITE',None)
        try:
            before=state()
            if index==4:
                v=page(sheet,6362)
                send(get(v,2501),245,0,None)
                send(get(v,6362),0x14e,1,None)
                send(v,273,6362+65536,get(v,6362))
                if not send(get(v,100),240,0,None):send(get(v,100),245,0,None)
                put(get(v,101),'' if invalid else '2')
            elif index==8:
                v=page(sheet,6379)
                send(get(v,6374),245,0,None)
                put(get(v,6375),viewer)
                put(get(v,6379),'0' if invalid else '23')
                send(get(v,6380),245,0,None)
            else:
                v=page(sheet,6306)
                choose(v,6306,65001)
                choose(v,6307,936)
                if invalid:send(get(v,6307),0x14e,c.c_size_t(-1).value,None)
            click(sheet,0x3021)
            if failure or invalid:
                err=wait_for(p.pid,lambda h:label(h)=='NSFW-Zip' and get(h,65535))
                isolation.verify()
                msg=label(get(err,65535))
                user.PostMessageW(err,16,0,0)
                wait(lambda:user.IsWindowEnabled(sheet))
                if failure:
                    assert ('未能恢复' if failure=='rollback' else '原设置已保留') in msg,msg
                else:assert {4:'内存限制',8:'1 到 30',6:'有效的文件名'}[index] in msg,msg
            else:
                wait(lambda:not user.IsWindowEnabled(get(sheet,0x3021)))
                isolation.verify()
        finally:
            finish(p,main,sheet,False)
            isolation.verify()
        after=state()
        if failure=='rollback':
            assert after.pop('PasswordCP')[0]==936 and after==before
        elif failure or invalid:assert after==before,(index,failure)
        elif index==4:assert after['PermanentDelete'][0]==1 and after['MemLimit'][0]==2
        elif index==8:assert after['ImageViewerPath'][0]==str(viewer) and after['MenuPreviewLimit'][0]==23
        else:assert after['FileCP'][0]==65001 and after['PasswordCP'][0]==936
    winreg.SetValueEx(second,'PermanentDelete',0,winreg.REG_DWORD,0)
    winreg.SetValueEx(second,'FileCP',0,winreg.REG_DWORD,932)
    if 'PasswordCP' in snapshot(second):winreg.DeleteValue(second,'PasswordCP')
    isolation.verify()
    for index,name in [(4,'MemLimit'),(8,'ArchiveKeys'),(6,'PreviewUncertain')]:
        apply(index,invalid=True)
        apply(index,name)
        if index==6:apply(index,'rollback')
        apply(index)
        print('PASS page validation, write failure, cancel and successful apply',index,flush=True)

def encoding_suite():
    start()
    switch('PermanentDelete',0)
    switch('FileCP',0)
    switch('PasswordCP',936)
    switch('PreviewUncertain',1)
    a=make('short1','中.txt','gbk')
    b=make('short2','中.jpg','gbk')
    for case,steps in [('single',[936,936]),('batch',[936]),('fresh',[936,936]),('cancel',[None])]:
        dest=OUT/case
        p=subprocess.Popen([g,'--auto',a,b,'--output',dest])
        try:
            for cp in steps:
                w=wait_for(p.pid,lambda x:get(x,6314))
                assert send(get(w,6314),0x1004,0,None)==1
                assert send(get(w,6315),0xf0,0,None)
                if cp:
                    choose(w,6306,65001)
                    assert '无法解码' in label(get(w,110))
                    choose(w,6306,cp)
                    assert label(get(w,110)).startswith('中.')
                if case=='batch':send(get(w,6316),245,0,None)
                click(w,1 if cp else 2)
                wait(lambda:not user.IsWindow(w))
            p.wait(4)
            if case=='cancel':
                assert p.returncode and not tree(dest)
            else:
                assert p.returncode==0 and sorted(tree(dest))==['中.jpg','中.txt']
        finally:
            if p.poll() is None:p.kill();p.wait()
    assert snapshot(key)['FileCP'][0]==0 and snapshot(key)['PasswordCP'][0]==936
    switch('PreviewUncertain',0)
    print('PASS encoding scope, batch reuse, new batch and cancellation',flush=True)
    for n,(codec,cp,name) in enumerate([('gbk',936,'简体中文文件.txt'),('cp932',932,'日本語のテスト.txt'),
                                       ('cp950',950,'繁體中文檔案.txt'),('utf8',65001,'表情😀.txt')]):
        src=make(f'browse{n}',name,codec)
        p=subprocess.Popen([APP/'NSFW-Zip.exe',src])
        main=None
        try:
            main=wait_for(p.pid,lambda x:str(src) in label(x))
            time.sleep(.18)
            click(main,1073)
            popup=wait_for(p.pid,lambda h:send(h,0x1e1,0,None))
            menu=send(popup,0x1e1,0,None)
            assert user.GetMenuItemID(menu,7)==8
            # A new popup starts without a selection. Up selects the last
            # command. Target the popup itself and verify the highlight.
            for _ in range(10):
                state=user.GetMenuState(menu,7,0x400)
                assert state!=-1
                if state & 128:break
                assert user.PostMessageW(popup,256,38,0x1480001)
                time.sleep(.10)
            else:raise AssertionError('Could not select Compare in encoding menu')
            assert user.PostMessageW(popup,256,13,0x1c0001)
            w=wait_for(p.pid,lambda x:get(x,6314))
            choose(w,6306,cp)
            assert label(get(w,110))==name
            click(w)
            wait(lambda:user.IsWindowEnabled(main))
            time.sleep(.22)
            wait(lambda:str(src) in label(main))
        finally:stop(p,main)
        exercise('extract'+str(n),[src],[],[name])
    switch('FileCP',932)
    exercise('legacy-password',[make('pw','日本語.txt','cp932',password.encode('gbk'))],[(password,936)],['日本語.txt'])
    exercise('keep-utf8',[make('unicode','字符😀.txt',flag=True)],[],['字符😀.txt'])
    exercise('keep-extra',[make('extra','旧.txt','gbk',alias='新😀.txt')],[],['新😀.txt'])
    switch('FileCP',0)

def failures():
    d=fixture('failures')
    path=d/'1.zip'
    with zipfile.ZipFile(path,'w') as z:z.writestr('sub/file.txt','content')
    blocked=d/'2.7z'
    with py7zr.SevenZipFile(blocked,'w',password=other,header_encryption=True) as z:
        z.writestr(b'payload','data.txt')
    p=subprocess.Popen([APP/'NSFW-Zip.exe',str(path)+'\\sub\\'])
    main=None
    try:
        main=wait_for(p.pid,lambda x:str(path) in label(x))
        time.sleep(.22)
        title=label(main)
        assert 'sub' in title,title
        click(main,742)
        w=wait_for(p.pid,lambda x:get(x,6311))
        click(w,2)
        wait(lambda:user.IsWindowEnabled(main))
        assert label(main)==title
        click(main,742)
        w=wait_for(p.pid,lambda x:get(x,6311))
        put(get(w,120),other)
        click(w)
        wait(lambda:blocked.name in label(main))
        click(main,741)
        wait(lambda:path.name in label(main))
        click(main,742)
        w=wait_for(p.pid,lambda x:get(x,6311))
        assert not label(get(w,120))
        click(w,2)
        wait(lambda:user.IsWindowEnabled(main))
        title=label(main)
        blocked.rename(d/'other.bin')
        (d/'2.zip').write_bytes(b'broken')
        click(main,742)
        w=wait_for(p.pid,lambda x:x!=main and get(x,65535))
        user.PostMessageW(w,16,0,0)
        wait(lambda:user.IsWindowEnabled(main))
        assert label(main)==title
    finally:stop(p,main)
    print('PASS password cancellation and corrupt neighbour preserve subdirectory',flush=True)

def installed_vault():
    private=isolation.local(OUT/'installed.dat.test-vault')
    isolation.require(not private.exists() and os.environ['NSFW_TEST_HIVE']==str(OUT/'installed.dat'),
                      'Expected the test-only vault and hive')
    windows_open=[]
    try:
        for name,pw in [('one',password),('two',other)]:
            p=subprocess.Popen([desktop/'NSFW-Zip.exe',OUT])
            main=wait_for(p.pid,lambda w:str(OUT) in label(w))
            click(main,903)
            v=wait_for(p.pid,lambda h:get(h,108) and get(h,109))
            windows_open.append((p,main,v))
            put(get(v,102),name)
            put(get(v,103),pw)
            send(v,273,105,None)
        p,main,v=windows_open[0]
        click(v)
        wait(lambda:user.IsWindowEnabled(main))
        isolation.verify()
        saved=private.read_bytes()
        assert saved and password.encode('utf-16le') not in saved
        p,main,v=windows_open[1]
        click(v)
        alert=wait_for(p.pid,lambda h:get(h,65535) and '其他窗口' in label(get(h,65535)))
        isolation.verify()
        assert private.read_bytes()==saved
        user.PostMessageW(alert,16,0,0)
        wait(lambda:user.IsWindowEnabled(v))
        click(v,2)
        confirm=wait_for(p.pid,lambda h:get(h,6) and get(h,7))
        click(confirm,6)
        wait(lambda:user.IsWindowEnabled(main))
        assert private.read_bytes()==saved
        print('PASS installed test managers reject stale saves in the private vault',flush=True)
    finally:
        for p,main,v in windows_open:
            if user.IsWindow(v):p.kill();p.wait()
            else:stop(p,main)
        isolation.verify()

try:
    encoding_suite()
    failures()
finally:
    reset()
transfer_suite()
page_suite()
installed_vault()
