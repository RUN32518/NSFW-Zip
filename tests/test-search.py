"""Exercise search in the actual portable panel, on a private desktop."""
import runpy
import sys
from pathlib import Path

sys.argv.append('--portable-only')
globals().update({n:v for n,v in runpy.run_path(str(Path(__file__).with_name('benchmark-desktop.py'))).items()
                  if not n.startswith('__')})
archive=work/'find.zip'
marker=bytes((37,92,198))
bmp=struct.pack('<2sIHHIIiiHHIIiiII',b'BM',54+12288,0,0,54,40,64,64,1,24,0,12288,0,0,0,0)+marker*4096
with zipfile.ZipFile(archive,'w') as z:
    for i in range(90):z.writestr(f'{i:03}.txt',str(i))
    z.writestr('top.bmp',bmp)
    z.writestr('nested/深层/Target.BMP',bmp)
    z.writestr('nested/深层/other.txt','other')
    z.writestr('nested/item.dat','test')
    z.writestr('empty/','')

def count():
    return send(view,0x1004,0,None)

def press(hwnd,vk,ctrl=False):
    u.SetFocus(hwnd)
    assert u.GetFocus()==hwnd
    state=(c.c_ubyte*256)()
    state[17]=state[162]=128*ctrl
    assert u.SetKeyboardState(state)
    try:
        key(hwnd,vk)
        time.sleep(.18)
    finally:
        u.SetKeyboardState((c.c_ubyte*256)())

def query(text,n):
    assert send(get(panel,6440),12,0,c.c_wchar_p(text))
    time.sleep(.32)
    assert count()==n,(text,count(),n)

def choose(index,n):
    box=get(panel,6441)
    assert send(box,0x14e,index,None)==index
    send(panel,273,6441+65536,box)
    assert count()==n,(index,count(),n)

def select_first():
    press(view,36)
    assert send(view,0x1032,0,None)==1

def extract(name):
    dest=work/name
    dest.mkdir()
    u.PostMessageW(main,273,1071,0)
    dlg=p.wait_for(lambda:next((h for h in handles(p.pid) if get(h,103) and get(h,101)),None),4)
    assert send(get(dlg,101),12,0,c.c_wchar_p(str(dest)+'\\'))
    u.PostMessageW(dlg,273,1,0)
    p.wait_for(lambda:not u.IsWindow(dlg) and u.IsWindowEnabled(main) and any(dest.iterdir()),6)
    time.sleep(.25)
    return {f.name:f.read_bytes() for f in dest.rglob('*') if f.is_file()}

with Process(managers[1],archive) as p:
    main,view=p.wait_for(lambda:list_ready(p,93),6)
    panel=u.GetParent(view)
    assert u.AttachThreadInput(k.GetCurrentThreadId(),p.tid,1)
    try:
        u.SetActiveWindow(main)
        u.MoveWindow(main,0,0,860,540,True)
        send(main,273,703,None)
        press(view,35)
        state=lambda:(count(),send(view,0x1027,0,None),send(view,0x100c,-1,1),send(view,0x100c,-1,2))
        before=state()
        press(view,ord('F'),True)
        edit=get(panel,6440)
        assert edit and u.GetFocus()==edit
        query('taRG',1)
        query('*.bmp;*.DAT',3)
        send(get(panel,6442),245,0,None)
        assert count()==1
        send(get(panel,6442),245,0,None)
        query('',97)
        choose(1,2)
        choose(2,3)
        choose(0,97)
        query('missing',0)
        assert not u.IsWindowEnabled(get(panel,6443))
        press(edit,27)
        assert not get(panel,6440) and before==state(),(before,state())
        print('PASS Ctrl+F, keywords, wildcard list, recursion, type filters, Escape and scroll',flush=True)
        send(main,273,743,None)
        query('Target',1)
        send(main,273,700,None)
        p.wait_for(lambda:pixels(view,marker)>500,6)
        send(main,273,703,None)
        select_first()
        assert extract('single')=={'Target.BMP':bmp}
        query('深层',1)
        select_first()
        assert extract('subtree')=={'Target.BMP':bmp,'other.txt':b'other'}
        query('深层;Target',2)
        press(view,ord('A'),True)
        assert send(view,0x1032,0,None)==2
        assert extract('overlap')=={'Target.BMP':bmp,'other.txt':b'other'}
        query('Target',1)
        select_first()
        send(get(panel,6443),245,0,None)
        assert not get(panel,6440) and '深层' in label(main) and count() in (2,3),label(main)
        assert send(view,0x1032,0,None)==1
        print('PASS thumbnail pixels, selected file, complete folder, locate and select',flush=True)
        send(main,273,743,None)
        query('other',1)
        send(get(panel,6444),245,0,None)
        assert '深层' in label(main)
        send(main,273,735,None)
        send(main,273,743,None)
        query('深层',1)
        select_first()
        press(view,13)
        assert not get(panel,6440) and '深层' in label(main)
        print('PASS search from subfolder, return and open result folder',flush=True)
    finally:
        u.AttachThreadInput(k.GetCurrentThreadId(),p.tid,0)
    close_manager(p,main,1)
assert exclusive(archive)
