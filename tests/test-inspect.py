"""Whole-archive planning and interactive comparison in a disposable portable profile."""
from pathlib import Path
import os,runpy
os.environ['NSFW_TEST_PORTABLE']='1'
globals().update({k:v for k,v in runpy.run_path(str(Path(__file__).with_name('test-batch.py'))).items() if not k.startswith('__')})

def select(w,i,n):
    assert send(get(w,i),0x14e,n,None)==n
    send(w,273,i+65536,get(w,i))

def preview_ready(pid):
    return wait_for(pid,lambda h:get(h,6602) and user.IsWindowEnabled(get(h,1)))

def output_paths(w,base):
    tree=get(w,6606)
    rows=[]
    send(tree,0x110b,9,None)  # TVM_SELECTITEM, TVGN_CARET
    row=send(tree,0x110a,0,None)
    while row:
        send(tree,0x110b,9,row)
        path=Path(label(get(w,6611)))
        rows.append(path.relative_to(base).as_posix())
        row=send(tree,0x110a,6,row)
    return sorted(rows)

def preview(case,mode,items,extra=False):
    d=fixture(case)
    z=d/'作品.zip'
    dest=d/'out'
    writezip(z,items)
    before=tree(d)
    p=subprocess.Popen([g,'x','-ad','-o'+str(d/'作品'),z],cwd=d)
    try:
        w=wait_for(p.pid,lambda h:get(h,6600))
        select(w,104,mode)
        send(get(w,100),0x14e,c.c_size_t(-1).value,None)
        put(get(w,100),dest)
        click(w,6600)
        v=preview_ready(p.pid)
        if extra:
            select(v,6602,1)
            preview_ready(p.pid)
            assert '过滤 0' in label(get(v,6607))
            select(v,6602,mode)
            preview_ready(p.pid)
            assert '过滤 1' in label(get(v,6607))
            send(get(v,6604),245,0,None)
            preview_ready(p.pid)
            assert '过滤 0' in label(get(v,6607))
            send(get(v,6604),245,0,None)
            put(get(v,6603),d/'moved')
            preview_ready(p.pid)
            assert 'moved' in label(get(v,6611))
            dest=d/'moved'
        stats=label(get(v,6607))
        assert user.IsWindowEnabled(get(v,1)),stats
        assert send(get(v,6605),0x1105,0,None)>0
        shown=output_paths(v,dest)
        assert shown and tree(d)==before,(shown,stats)
        click(v)
        wait_for(p.pid,lambda h:h==w and user.IsWindowEnabled(w))
        assert tree(d)==before and send(get(w,104),0x147,0,None)==mode
        click(w)
        assert p.wait(6)==0
        actual=sorted(f.relative_to(dest).as_posix() for f in dest.rglob('*'))
        assert shown==actual,(case,shown,actual,stats)
        print('PASS',case,stats,flush=True)
    finally:
        if p.poll() is None:p.kill();p.wait()
        isolation.verify()

def previews():
    sample=[('旧名/相册/'+n,b'img') for n in ('A/01.jpg','A/02.jpg','B/01.jpg')]
    for mode in range(1,6):preview('mode'+str(mode),mode,sample)
    preview('loose',3,[('single','x')])
    preview('empty',4,[('A/',None),('B/C/',None)])
    preview('deep',3,[('A/B/C/a','x')])
    preview('filter',2,[('A/B/a','x'),('Thumbs.db','ignore')],True)


def pending():
    d=fixture('pending')
    a,b=d/'a.zip',d/'b.zip'
    writezip(a,[('._test','maybe'),('test','new')])
    writezip(b,[('other','test')])
    before=tree(d)
    p=subprocess.Popen([g,'x','-ad','*.zip'],cwd=d)
    try:
        w=wait_for(p.pid,lambda h:get(h,6600))
        select(w,104,2)
        put(get(w,100),d/'dest')
        click(w,6600)
        v=preview_ready(p.pid)
        assert send(get(v,6608),0x146,0,None)==2
        assert '待确认' in label(get(v,6607)),label(get(v,6607))
        select(v,6608,1)
        preview_ready(p.pid)
        assert '1 个文件' in label(get(v,6607))
        select(v,6602,4)
        click(v,2)
        wait_for(p.pid,lambda h:w==h and user.IsWindowEnabled(w))
        assert send(get(w,104),0x147,0,None)==2
        click(w,2)
        p.wait(4)
        assert tree(d)==before
        print('PASS pending, multi-archive preview and cancel',flush=True)
    finally:
        if p.poll() is None:p.kill();p.wait()
        isolation.verify()

def preview_position(lang):
    winreg.SetValueEx(key,'Lang',0,winreg.REG_SZ,lang)
    isolation.verify()
    d=fixture('position-'+lang)
    z=d/'album.zip'
    dest=d/'out'
    writezip(z,[('root/A/pic.jpg','a'),('root/B/pic.jpg','b'),('root/B/Thumbs.db','os'),
                ('root/C/dir/item.txt','c'),('root/D/repeat.txt','first'),('root/D/repeat.txt','second')])
    writezip(d/'second.zip',[('root/A/pic.jpg','one'),('root/B/pic.jpg','two')])
    before=tree(d)
    p=subprocess.Popen([g,'x','-ad','*.zip'],cwd=d)
    try:
        w=wait_for(p.pid,lambda h:get(h,6600))
        select(w,104,2)
        put(get(w,100),dest)
        click(w,6600)
        v=preview_ready(p.pid)
        left,right=get(v,6605),get(v,6606)
        def row(t,*indices):
            h=send(t,0x110a,0,None)
            for depth,i in enumerate(indices):
                if depth:h=send(t,0x110a,4,h)
                for _ in range(i):h=send(t,0x110a,1,h)
                assert h,(depth,indices)
            return h
        def selected(t):
            return send(t,0x110a,9,None)
        def expanded(t,*indices):
            return bool(send(t,0x1127,row(t,*indices),32)&32)
        def pick(*indices):
            send(left,0x110b,9,row(left,*indices))
        def mode(n):
            select(v,6602,n)
            preview_ready(p.pid)
        def toggle():
            send(get(v,6604),245,0,None)
            preview_ready(p.pid)
        def expect(path,*indices):
            actual=label(get(v,6611))
            assert Path(actual)==dest/path,(path,actual)
            assert selected(left)==row(left,*indices)
            assert selected(right)
        send(left,0x1102,1,row(left,0,0))
        send(right,0x1102,1,row(right,0,0))
        pick(0,1,0)
        toggle()
        expect('album/B/pic.jpg',0,1,0)
        assert not expanded(left,0,0) and not expanded(right,0,0)
        mode(4)
        expect('album/pic (1).jpg',0,1,0)
        mode(5)
        expect('album/album (2)/pic.jpg',0,1,0)
        pick(0,1)
        mode(2)
        expect('album/B',0,1)
        mode(4)
        expect('album',0,1)
        mode(5)
        expect('album/album (2)',0,1)
        mode(2)
        pick(0,1,1)
        toggle()
        assert selected(left)==row(left,0,1,1) and not selected(right)
        text=label(get(v,6611))
        assert 'Thumbs.db' in text and ('已过滤' if lang=='zh-cn' else 'Filtered out') in text,text
        toggle()
        expect('album/B/Thumbs.db',0,1,1)
        pick(0,3,1)
        select(v,6602,5)
        select(v,6602,4)
        toggle()
        expect('album/repeat (1).txt',0,3,1)
        assert not expanded(left,0,0)
        dest=d/'moved'
        put(get(v,6603),dest)
        preview_ready(p.pid)
        expect('album/repeat (1).txt',0,3,1)
        mode(2)
        select(v,6608,1)
        preview_ready(p.pid)
        assert selected(left)==row(left,0) and expanded(left,0,0)
        assert selected(right)==row(right,0)
        click(v,2)
        wait_for(p.pid,lambda h:h==w and user.IsWindowEnabled(w))
        click(w,2)
        p.wait(5)
        assert tree(d)==before
        print('PASS',lang,'tree expansion, file and folder mapping, duplicates, filtering and source reset',flush=True)
    finally:
        if p.poll() is None:p.kill();p.wait()
        winreg.SetValueEx(key,'Lang',0,winreg.REG_SZ,'zh-cn')
        isolation.verify()

def large_preview():
    d=fixture('large-preview')
    z=d/'large.zip'
    n=50000
    with zipfile.ZipFile(z,'w') as out:
        for i in range(n):
            out.writestr(zipfile.ZipInfo(f'root/group{i//100:04}/item{i:06}.txt'),'x')
    writezip(d/'small.zip',[('one.txt','x')])
    before=tree(d)
    p=subprocess.Popen([g,'x','-ad','*.zip'],cwd=d)
    try:
        w=wait_for(p.pid,lambda h:get(h,6600))
        select(w,104,2)
        put(get(w,100),d/'out')
        def start_preview():
            click(w,6600)
            v=wait_for(p.pid,lambda h:get(h,6602))
            assert not user.IsWindowEnabled(get(v,1))
            return v
        def ready():
            end=time.monotonic()+20
            while not user.IsWindowEnabled(get(v,1)):
                assert user.IsWindow(v) and time.monotonic()<end,label(get(v,6607))
                # Probe the dialog thread while planning and populating both trees.
                assert user.SendMessageTimeoutW(v,0,0,0,2,500,None)
                time.sleep(.015)
        def returned():
            # EndDialog re-enables the owner before destroying the tree controls.
            wait_for(p.pid,lambda h:h==w and user.IsWindowEnabled(w) and not user.IsWindow(v))
            send(w,0,0,None)  # Wait for the owner to finish handling Preview.
            assert tree(d)==before
            z.rename(d/'released')
            (d/'released').rename(z)

        v=start_preview()
        send(v,273,1,None)  # Ignore Apply while the archive is still loading.
        assert user.IsWindow(v)
        click(v,2)
        returned()
        v=start_preview()
        select(v,6608,1)
        ready()
        assert '1 个文件' in label(get(v,6607))
        select(v,6608,0)
        wait_for(p.pid,lambda h:h==v and send(get(v,6605),0x1105,0,None)>0)
        assert not user.IsWindowEnabled(get(v,1))
        user.PostMessageW(v,16,0,0)
        returned()
        assert send(get(w,104),0x147,0,None)==2
        print('PASS cancel open, supersede source, close during tree fill and release',flush=True)

        v=start_preview()
        ready()
        left,right=get(v,6605),get(v,6606)
        assert all(send(t,0x1105,0,None)==n+501 for t in (left,right))
        def groups():
            first=send(left,0x110a,4,send(left,0x110a,0,None))
            return first,send(left,0x110a,1,first)
        for group in groups():send(left,0x1102,2,group)
        send(left,0x110b,9,send(left,0x110a,4,groups()[1]))
        assert label(get(v,6611)).endswith('item000100.txt')
        put(get(v,6603),'')
        wait_for(p.pid,lambda h:h==v and '请选择' in label(get(v,6607)))
        assert not user.IsWindowEnabled(get(v,1))
        put(get(v,6603),d/'moved')
        ready()
        assert 'moved' in label(get(v,6611))
        select(v,6602,5)
        time.sleep(.06)
        select(v,6602,4)
        send(get(v,6604),245,0,None)
        put(get(v,6603),d/'discarded')
        put(get(v,6603),d/'final')
        send(v,273,1,None)
        assert not user.IsWindowEnabled(get(v,1))
        ready()
        assert 'final' in label(get(v,6611)) and '50000 个文件' in label(get(v,6607))
        assert Path(label(get(v,6611)))==d/'final/large/item000100.txt'
        assert all(send(left,0x1127,group,32)&32 for group in groups())
        assert send(left,0x110a,9,None)==send(left,0x110a,4,groups()[1])
        assert send(left,0x1105,0,None)==n+501 and send(right,0x1105,0,None)==n+1
        click(v)
        returned()
        assert send(get(w,104),0x147,0,None)==4 and 'final' in label(get(w,100))
        click(w,2)
        p.wait(5)
        assert tree(d)==before
        print('PASS 50k entries, invalid path recovery, latest mode and path, read-only Apply',flush=True)
    finally:
        if p.poll() is None:p.kill();p.wait()
        isolation.verify()

def preview_conflict():
    d=fixture('recheck')
    z=d/'source.zip'
    writezip(z,[('item.txt','new')])
    dest=d/'out'
    dest.mkdir()
    old=dest/'item.txt'
    old.write_text('old')
    p=subprocess.Popen([g,'x','-ad','-o'+str(d/'source'),z],cwd=d)
    try:
        w=wait_for(p.pid,lambda h:get(h,6600))
        select(w,104,1)
        put(get(w,100),dest)
        click(w,6600)
        v=preview_ready(p.pid)
        assert '冲突 1' in label(get(v,6607))
        put(get(v,6603),d/'absent')
        preview_ready(p.pid)
        assert '冲突 0' in label(get(v,6607)) and not (d/'absent').exists()
        put(get(v,6603),dest)
        preview_ready(p.pid)
        assert '冲突 1' in label(get(v,6607))
        assert old.read_text()=='old'
        click(v)
        wait_for(p.pid,lambda h:h==w and user.IsWindowEnabled(w))
        old.write_text('changed since preview')
        click(w)
        conflict=wait_for(p.pid,lambda h:get(h,6241))
        assert '21 字节' in label(get(conflict,6242)),label(get(conflict,6242))
        click(conflict,6246)
        assert p.wait(5)==0 and old.read_text()=='changed since preview'
        assert (dest/'item (1).txt').read_text()=='new'
        print('PASS conflict recheck',flush=True)
    finally:
        if p.poll() is None:p.kill();p.wait()
        isolation.verify()

def bmp(color,width=80,height=64):
    pixels=bytes(color)*(width*height)
    return struct.pack('<2sIHHIIiiHHIIiiII',b'BM',54+len(pixels),0,0,54,40,
                       width,height,1,24,0,len(pixels),0,0,0,0)+pixels

def check_images(dlg,expected):
    from ctypes import wintypes as wt
    gdi=c.windll.gdi32
    last=None
    for ident,value in zip((6628,6629),expected):
        w=get(dlg,ident)
        assert w and user.IsWindowVisible(w)
        r=wt.RECT()
        user.GetWindowRect(w,c.byref(r))
        if last:
            assert last.right<r.left and last.top==r.top and last.bottom==r.bottom
        last=r
        if isinstance(value,str):
            assert value in label(w),(ident,label(w))
            continue
        rect=wt.RECT()
        user.GetClientRect(w,c.byref(rect))
        dc=user.GetDC(w)
        mem=gdi.CreateCompatibleDC(dc)
        image=gdi.CreateCompatibleBitmap(dc,rect.right,rect.bottom)
        old=gdi.SelectObject(mem,image)
        try:
            assert user.PrintWindow(w,mem,3)
            pixel=gdi.GetPixel(mem,rect.right//2,rect.bottom//2)
            assert pixel==int.from_bytes(bytes(value),'big'),(ident,hex(pixel),label(w))
        finally:
            gdi.SelectObject(mem,old)
            gdi.DeleteObject(image)
            gdi.DeleteDC(mem)
            user.ReleaseDC(w,dc)

def compare(case,existing,incoming,result,mode='--auto',images=None):
    english=case.endswith('-en')
    change=case.startswith('encrypted-change')
    d=fixture(case)
    z=d/'sample.zip'
    disk=d/('._test.bin' if case=='probe' else 'test.bin')
    if images:disk=d/'sample.BMP'
    if case.startswith('encrypted'):
        with pyzipper.AESZipFile(z,'w',encryption=pyzipper.WZ_AES) as out:
            out.setpassword(password.encode())
            out.writestr(disk.name,incoming)
    elif case=='solid':
        z=z.with_suffix('.7z')
        with py7zr.SevenZipFile(z,'w') as out:
            out.writestr(b'preceding block','first.bin')
            out.writestr(incoming,disk.name)
        mode='--here'
    else:writezip(z,[(disk.name,incoming)])
    disk.write_bytes(existing)
    os.utime(disk,(1234567890,1234567890))
    old=digest(z.read_bytes())
    p=subprocess.Popen([g,mode,z,'--delete'],cwd=d)
    handle=None
    try:
        conflict=wait_for(p.pid,lambda h:get(h,6620) and user.IsWindowVisible(get(h,6620)))
        if case in ('locked','image-locked','image-locked-size'):
            handle=c.windll.kernel32.CreateFileW(str(disk),0x80000000,0,None,3,0,None)
            assert handle!=-1
        click(conflict,6620)
        dlg=wait_for(p.pid,lambda h:get(h,6624))
        if case.startswith('encrypted'):
            pw=wait_for(p.pid,lambda h:get(h,6305))
            if images:
                # The password prompt holds the incoming stream open. Check
                # the result before decoding can complete, without a timing race.
                assert label(get(dlg,6629))==('Loading...' if english else '正在加载...')
                if len(existing)!=len(incoming):
                    assert label(get(dlg,6624))==('Different contents (different sizes)' if english
                                                 else '文件内容不同（大小不同）')
                    assert label(get(dlg,2))==('Cancel preview' if english else '取消预览')
                else:
                    assert label(get(dlg,6624))==('Comparing...' if english else '正在比较...')
            if case.startswith('encrypted-cancel'):click(pw,2)
            else:
                if change:disk.write_bytes(b'changed')
                choose(pw,6307,65001)
                put(get(pw,120),password if not case.startswith('encrypted-wrong') else other)
                click(pw)
        if case=='image-close':
            assert '正在比较' in label(get(dlg,6624))
            user.PostMessageW(dlg,16,0,0)
        else:
            if case=='cancel':click(dlg,2)
            wait_for(p.pid,lambda h:h==dlg and label(get(h,2))==('Close' if english else '关闭'))
            assert result in label(get(dlg,6624)),(case,label(get(dlg,6624)))
            assert disk.name in label(get(dlg,6622)) and disk.name in label(get(dlg,6623))
            if images:check_images(dlg,images)
            else:assert not get(dlg,6628) and not get(dlg,6629)
            click(dlg,2)
        if handle is not None:c.windll.kernel32.CloseHandle(handle);handle=None
        wait_for(p.pid,lambda h:h==conflict and user.IsWindowEnabled(h))
        assert z.exists() and digest(z.read_bytes())==old
        assert disk.read_bytes()==(b'changed' if change else existing)
        if case!='probe':assert not any(d.glob('.nsfw-*'))
        if case=='image-overwrite':
            click(conflict,6244)
            assert p.wait(4)==0 and not z.exists() and disk.read_bytes()==incoming
        elif case=='keep-both':
            click(conflict,6246)
            assert p.wait(4)==0 and not z.exists() and (d/'test (1).bin').read_bytes()==incoming
        elif case=='skip':
            click(conflict,6245)
            # The progress button can change to Close before the error
            # message disables its owner. Dismiss the child first, just as
            # in the taskbar recovery test, then close the enabled owner.
            msg=wait_for(p.pid,lambda w:get(w,20) and get(w,65535))
            owner=user.GetWindow(msg,4)
            assert owner and get(owner,446)
            user.PostMessageW(msg,16,0,0)
            deadline=time.monotonic()+5
            while p.poll() is None and time.monotonic()<deadline:
                if (not user.IsWindow(msg) and owner in windows(p.pid)
                        and user.IsWindowEnabled(owner) and '关闭' in label(get(owner,2))):
                    user.PostMessageW(owner,16,0,0)
                    break
                time.sleep(.05)
            assert p.wait(2)!=0 and z.exists() and disk.read_bytes()==existing
        else:
            click(conflict,2)
            assert p.wait(5)!=0 and z.exists()
        assert not any(d.glob('.nsfw-*'))
        if case in ('large','cancel'):
            assert digest(disk.read_bytes())==digest(existing)
            disk.unlink()
        print('PASS',case,result,flush=True)
    finally:
        if handle is not None:c.windll.kernel32.CloseHandle(handle)
        if p.poll() is None:p.kill();p.wait()
        isolation.verify()

def image_comparisons():
    red,blue=(15,25,220),(210,30,10)
    a,b=bmp(red),bmp(blue)
    compare('image-equal',a,a,'相同',images=(red,red))
    compare('image-same-pixels',a+b'a',a+b'b','不同',images=(red,red))
    compare('image-overwrite',a,b,'不同',images=(red,blue))
    compare('image-normal',a,bmp(blue,120),'不同','--here',(red,blue))
    compare('image-invalid',a,bytes(len(a)),'不同',images=(red,'损坏'))
    compare('image-invalid-left',b'bad',b,'不同',images=('损坏',blue))
    compare('image-locked',a,b,'无法比较',images=('无法读取',blue))
    compare('image-locked-size',a,bmp(blue,120),'无法比较',images=('无法读取',blue))
    compare('encrypted-image',a,b,'不同',images=(red,blue))
    compare('encrypted-cancel-image',a,b,'已取消',images=(red,'取消'))
    compare('encrypted-cancel-size',a,bmp(blue,120),'不同',images=(red,'取消'))
    compare('encrypted-change-size',a,bmp(blue,120),'目标文件已变化',images=('磁盘文件已变化',blue))
    compare('encrypted-wrong-size',a,bmp(blue,120),'大小不同',images=(red,'无法读取'))
    compare('encrypted-wrong-image',a,b,'无法比较',images=(red,'无法读取'))
    winreg.SetValueEx(key,'Lang',0,winreg.REG_SZ,'en')
    isolation.verify()
    try:
        compare('encrypted-size-en',a,bmp(blue,120),'Different contents (different sizes)',images=(red,blue))
        compare('encrypted-equal-en',a,a,'Identical contents',images=(red,red))
    finally:
        winreg.SetValueEx(key,'Lang',0,winreg.REG_SZ,'zh-cn')
        isolation.verify()
    large=bmp(red,4096,4096)
    compare('image-limit',large,large,'相同',images=('32 MiB','32 MiB'))
    loading=bmp(red,4096,2560)
    compare('image-close',loading,loading,'关闭',images=(red,red))

def comparisons():
    compare('same',b'ab',b'ab','相同')
    compare('same-size',b'ab',b'ac','不同')
    compare('normal',b'ab',b'cd','不同','--here')
    compare('size',b'ab',b'abc','不同')
    compare('empty-files',b'',b'','相同')
    compare('locked',b'ab',b'ab','无法比较')
    compare('skip',b'ab',b'cd','不同')
    compare('keep-both',b'ab',b'cd','不同')
    compare('solid',b'abc',b'abc','相同')
    compare('probe',b'abc',b'abc','相同','--rename')
    for name,result in [('encrypted-ok','相同'),('encrypted-cancel','已取消'),
                        ('encrypted-wrong','无法比较'),('encrypted-change','变化')]:
        compare(name,b'abc',b'abc',result)
    large=b'abcd'*(16*1024*1024)
    compare('large',large,large,'相同')
    compare('cancel',large,large,'已取消')

if __name__=='__main__':
    try:
        start()
        isolation.verify()
        previews()
        pending()
        for lang in ('zh-cn','en'):preview_position(lang)
        large_preview()
        preview_conflict()
        comparisons()
        image_comparisons()
    finally:
        reset()
        isolation.verify()
