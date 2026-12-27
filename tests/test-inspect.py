"""Whole-archive planning and interactive comparison in a disposable portable profile."""
from pathlib import Path
import os,runpy
os.environ['NSFW_TEST_PORTABLE']='1'
globals().update({k:v for k,v in runpy.run_path(str(Path(__file__).with_name('test-batch.py'))).items() if not k.startswith('__')})

def select(w,i,n):
    assert send(get(w,i),0x14e,n,None)==n
    send(w,273,i+65536,get(w,i))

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
        v=wait_for(p.pid,lambda h:get(h,6602))
        if extra:
            select(v,6602,1)
            assert '过滤 0' in label(get(v,6607))
            select(v,6602,mode)
            assert '过滤 1' in label(get(v,6607))
            send(get(v,6604),245,0,None)
            assert '过滤 0' in label(get(v,6607))
            send(get(v,6604),245,0,None)
            put(get(v,6603),d/'moved')
            wait_for(p.pid,lambda h:h==v and 'moved' in label(get(v,6611)))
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
        v=wait_for(p.pid,lambda h:get(h,6602))
        assert send(get(v,6608),0x146,0,None)==2
        assert '待确认' in label(get(v,6607)),label(get(v,6607))
        select(v,6608,1)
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
        v=wait_for(p.pid,lambda h:get(h,6602))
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

def compare(case,existing,incoming,result,mode='--auto'):
    d=fixture(case)
    z=d/'sample.zip'
    disk=d/('._test.bin' if case=='probe' else 'test.bin')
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
        if case=='locked':
            handle=c.windll.kernel32.CreateFileW(str(disk),0x80000000,0,None,3,0,None)
            assert handle!=-1
        click(conflict,6620)
        dlg=wait_for(p.pid,lambda h:get(h,6624))
        if case.startswith('encrypted'):
            pw=wait_for(p.pid,lambda h:get(h,6305))
            if case=='encrypted-cancel':click(pw,2)
            else:
                if case=='encrypted-change':disk.write_bytes(b'changed')
                choose(pw,6307,65001)
                put(get(pw,120),password if case!='encrypted-wrong' else other)
                click(pw)
        if case=='cancel':click(dlg,2)
        wait_for(p.pid,lambda h:h==dlg and '关闭' in label(get(h,2)))
        assert result in label(get(dlg,6624)),(case,label(get(dlg,6624)))
        assert disk.name in label(get(dlg,6622)) and disk.name in label(get(dlg,6623))
        if handle is not None:c.windll.kernel32.CloseHandle(handle);handle=None
        click(dlg,2)
        wait_for(p.pid,lambda h:h==conflict and user.IsWindowEnabled(h))
        assert z.exists() and digest(z.read_bytes())==old
        assert disk.read_bytes()==(b'changed' if case=='encrypted-change' else existing)
        if case!='probe':assert not any(d.glob('.nsfw-*'))
        if case=='keep-both':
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
        previews()
        pending()
        preview_conflict()
        comparisons()
    finally:reset()
