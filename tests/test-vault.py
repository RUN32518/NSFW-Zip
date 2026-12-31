"""Concurrent password UI tests. Synthetic entries only, in a fresh portable copy."""
import runpy
from pathlib import Path
from contextlib import contextmanager
globals().update({k:v for k,v in runpy.run_path(str(Path(__file__).with_name("test-batch.py"))).items() if not k.startswith('__')})
isolation.require(vault==APP/'Config'/'Passwords.dat' and not vault.exists(),'Fresh test vault required')
start()
isolation.verify()
sample=OUT/'sample.zip'
writezip(sample,[('data.txt','sample')])

@contextmanager
def dialog(path=sample):
    p=subprocess.Popen([g,*(['x','-ad'] if path==sample else ['--auto']),path],cwd=OUT)
    w=None
    try:
        w=wait_for(p.pid,lambda h:get(h,6305) and get(h,120))
        yield p,w
    finally:
        if p.poll() is None:
            if w and user.IsWindowEnabled(w):click(w,2)
            try:p.wait(1)
            except subprocess.TimeoutExpired:p.kill();p.wait()
        isolation.verify()

def manage(p,w):
    click(w,6305)
    return wait_for(p.pid,lambda h:get(h,109) and get(h,108))

def fields(v,name,pw,note=''):
    for i,t in enumerate((name,pw,note)):put(get(v,102+i),t)

def add(v,name,pw,note=''):
    fields(v,name,pw,note)
    count=send(get(v,101),0x1004,0,None)
    send(v,273,105,None)
    assert send(get(v,101),0x1004,0,None)==count+1

def close(p,w,v):
    click(v)
    ready(p,w)

def selected(v,index):
    select_row(get(v,101),index)
    assert selection(get(v,101))==[index]

def expand(w):
    box=get(w,120)
    send(box,0x14f,1,None)
    assert send(box,0x157,0,None)

def pick(w,i):
    box=get(w,120)
    send(box,0x14f,0,None)
    assert send(box,0x14e,i,None)==i
    click(w,120+65536)

def names(w):
    box=get(w,120)
    result=[]
    for i in range(send(box,0x146,0,None)):
        buf=c.create_unicode_buffer(4096)
        send(box,0x148,i,buf)
        result.append(buf.value)
    return result

def alert(p,text,answer=1):
    a=wait_for(p.pid,lambda h:label(h)=='NSFW-Zip' and get(h,65535))
    assert text in label(get(a,65535)),text
    if answer==1:user.PostMessageW(a,16,0,0)
    else:
        assert get(a,answer)
        click(a,answer)
    time.sleep(.10)
    isolation.verify()

def ready(p,w):
    wait_for(p.pid,lambda h:h==w and user.IsWindowEnabled(h))
    isolation.verify()

def discard(p,w,v):
    click(v,2)
    alert(p,'放弃',6)
    ready(p,w)

with dialog() as (p,w),dialog() as (q,u):
    v=manage(p,w)
    close(p,w,v)
    assert not vault.exists()
    v,t=manage(p,w),manage(q,u)
    add(v,'A',password)
    add(t,'B',other)
    close(p,w,v)
    baseline=vault.read_bytes()
    click(t)
    alert(q,'其他窗口')
    assert vault.read_bytes()==baseline and label(get(t,102))=='B'
    discard(q,u,t)
    assert names(u)==['A']
    v,t=manage(p,w),manage(q,u)
    add(v,'B',other)
    close(p,w,v)
    baseline=vault.read_bytes()
    close(q,u,t)
    assert vault.read_bytes()==baseline and names(u)==['A','B']
    print('PASS first creation conflict and unchanged stale save',flush=True)

    v,t=manage(p,w),manage(q,u)
    selected(v,0)
    put(get(v,104),'note')
    send(v,273,106,None)
    selected(t,1)
    send(t,273,108,None)
    close(q,u,t)
    baseline=vault.read_bytes()
    click(v)
    alert(p,'其他窗口')
    assert vault.read_bytes()==baseline and label(get(v,104))=='note'
    discard(p,w,v)
    assert names(w)==['B','A']
    print('PASS interleaved update and reorder preserve latest save',flush=True)

    expand(w)
    t=manage(q,u)
    selected(t,0)
    send(t,273,109,None)
    close(q,u,t)
    assert names(w)==['B','A'] and names(u)==['A','B']
    pick(w,0)
    alert(p,'重新选择')
    assert not label(get(w,120)) and names(w)==['A','B']
    pick(w,1)
    time.sleep(.1)
    assert label(get(w,120))==other
    print('PASS reordered combo cleared, refreshed and reselected',flush=True)

    locked=make('test-locked','checked.txt',pw=other.encode())
    with dialog(locked) as (r,win):
        expand(win)
        t=manage(q,u)
        selected(t,0)
        send(t,273,107,None)
        close(q,u,t)
        pick(win,0)
        alert(r,'重新选择')
        assert not label(get(win,120)) and names(win)==['B']
        choose(win,6307,65001)
        pick(win,0)
        time.sleep(.1)
        assert label(get(win,120))==other
        click(win)
        assert r.wait(5)==0 and (OUT/'checked.txt').read_bytes()==b'payload'
    print('PASS stale prompt after deletion and actual encrypted extraction',flush=True)

    v=manage(p,w)
    fields(v,'C',password)
    click(v)
    alert(p,'新记录',2)
    assert label(get(v,102))=='C' and label(get(v,103))==password
    click(v)
    alert(p,'新记录',6)
    ready(p,w)
    assert names(w)==['B','C']
    v=manage(p,w)
    selected(v,0)
    put(get(v,102),'edited')
    select_row(get(v,101),1)
    alert(p,'所选记录',2)
    assert selection(get(v,101))==[0] and label(get(v,102))=='edited'
    select_row(get(v,101),1)
    alert(p,'所选记录',6)
    assert selection(get(v,101))==[1] and label(get(v,102))=='C'
    put(get(v,102),'discard')
    select_row(get(v,101),0)
    alert(p,'所选记录',7)
    assert label(get(v,102))=='edited'
    put(get(v,102),'D')
    click(v)
    alert(p,'所选记录',6)
    ready(p,w)
    assert names(w)==['D','C']
    print('PASS add/update, keep editing, discard and change selection',flush=True)

    v=manage(p,w)
    baseline=vault.read_bytes()
    selected(v,0)
    put(get(v,102),'draft')
    send(v,273,109,None)
    assert selection(get(v,101))==[1] and label(get(v,102))=='draft'
    click(v,107)
    alert(p,'删除所选记录',7)
    assert label(get(v,102))=='draft'
    user.PostMessageW(v,16,0,0)
    alert(p,'放弃',7)
    assert label(get(v,102))=='draft'
    click(v,107)
    alert(p,'删除所选记录',6)
    assert not label(get(v,102)) and not label(get(v,103))
    discard(p,w,v)
    assert vault.read_bytes()==baseline
    v=manage(p,w)
    selected(v,0)
    send(v,273,109,None)
    send(v,273,108,None)
    close(p,w,v)
    assert vault.read_bytes()==baseline
    print('PASS draft follows moves, delete, close, discard and no-op reorder',flush=True)

    # Deliberately hold the writer guard, then let the same edit retry.
    v=manage(p,w)
    add(v,'D',password)
    lock=vault.with_name('Passwords.dat.lock')
    lock.touch(exist_ok=False)
    click(v)
    alert(p,'稍后重试')
    assert vault.read_bytes()==baseline and label(get(v,102))=='D'
    lock.unlink()
    close(p,w,v)
    assert not lock.exists() and names(w)==['D','C','D']
    # Identical display names must not be used as unique record identifiers.
    pick(w,0)
    time.sleep(.12)
    assert label(get(w,120))==other
    pick(w,2)
    time.sleep(.12)
    assert label(get(w,120))==password
    v=manage(p,w)
    selected(v,2)
    put(get(v,103),other)
    click(v)
    alert(p,'所选记录',6)
    alert(p,'完全相同')
    assert selection(get(v,101))==[2]
    put(get(v,103),'')
    click(v)
    alert(p,'所选记录',6)
    alert(p,'请输入密码')
    discard(p,w,v)
    print('PASS busy writer, retry, identical labels, duplicate and empty validation',flush=True)

    # Change the secret without changing any of the labels or notes.
    t=manage(q,u)
    selected(t,1)
    put(get(t,103),other)
    send(t,273,106,None)
    close(q,u,t)
    assert names(w)==names(u)
    pick(w,1)
    alert(p,'重新选择')
    assert not label(get(w,120))
    pick(w,1)
    time.sleep(.12)
    assert label(get(w,120))==other
    print('PASS password-only change with identical visible labels',flush=True)

    # Launch two saves with no intermediate waits. The loser stays open.
    v,t=manage(p,w),manage(q,u)
    add(v,'X',password)
    add(t,'Y',other)
    click(v)
    click(t)
    for _ in range(100):
        time.sleep(.04)
        if user.IsWindowEnabled(w) or user.IsWindowEnabled(u):break
    assert bool(user.IsWindowEnabled(w))!=bool(user.IsWindowEnabled(u))
    if user.IsWindowEnabled(w):
        loser=(q,u,t)
        winner=w
    else:
        loser=(p,w,v)
        winner=u
    baseline=vault.read_bytes()
    proc,owner,manager_window=loser
    alert(proc,'密码库')
    discard(proc,owner,manager_window)
    assert vault.read_bytes()==baseline and not lock.exists()
    assert names(owner)==names(winner) and names(winner) in (['D','C','D','X'],['D','C','D','Y'])
    print('PASS simultaneous saves keep one complete result and notify the other writer',flush=True)

    v=manage(p,w)
    add(v,'Z',password)
    # Faults are confined to the standalone, synthetic file in this test copy.
    vault.write_bytes(b'invalid synthetic data')
    isolation.verify()
    click(v)
    alert(p,'其他窗口')
    assert vault.read_bytes()==b'invalid synthetic data'
    click(v,2)
    alert(p,'放弃',6)
    alert(p,'无法读取')
    ready(p,w)
    assert not names(w)
    pick(u,0)
    alert(q,'无法读取')
    assert not label(get(u,120))
    assert vault.read_bytes()==b'invalid synthetic data'
    print('PASS invalid replacement retained, stale password blocked',flush=True)
    vault.write_bytes(baseline)
    isolation.verify()

winreg.SetValueEx(key,'Lang',0,winreg.REG_SZ,'en')
isolation.verify()
with dialog() as (p,w):
    v=manage(p,w)
    fields(v,'Draft',other)
    select_row(get(v,101),0)
    alert(p,'Add a new entry',2)
    assert not selection(get(v,101)) and label(get(v,102))=='Draft'
    click(v)
    alert(p,'Add a new entry',7)
    ready(p,w)
    v=manage(p,w)
    selected(v,0)
    put(get(v,102),'new name')
    click(v)
    alert(p,'Update the selected entry',2)
    user.PostMessageW(v,16,0,0)
    alert(p,'Discard all',6)
    ready(p,w)
    assert vault.read_bytes()==baseline
    print('PASS English add, update, cancel, discard and window close',flush=True)
isolation.verify()
