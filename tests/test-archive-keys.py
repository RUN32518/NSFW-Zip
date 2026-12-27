"""Send key messages to a disposable portable manager on a private desktop."""
import runpy
import sys
from pathlib import Path

sys.argv.append('--portable-only')
globals().update({n:v for n,v in runpy.run_path(str(Path(__file__).with_name('benchmark-desktop.py'))).items()
                  if not n.startswith('__')})
folder=work/'neighbours'
folder.mkdir()
paths=[folder/f'item {i}.zip' for i in (1,2,10)]
for i,path in enumerate(paths):
    with zipfile.ZipFile(path,'w') as out:
        for j in range(5+i):
            out.writestr(f'{j}.txt','ok')

def cls(hwnd):
    name=c.create_unicode_buffer(100)
    u.GetClassNameW(hwnd,name,100)
    return name.value

def lists():
    return [h for h in handles(p.pid,main) if cls(h)=='SysListView32']

def focus(hwnd):
    u.SetFocus(hwnd)
    assert u.GetFocus()==hwnd,(hwnd,u.GetFocus())

def press(hwnd,vk,alt=False,ctrl=False,shift=False,repeat=False):
    focus(hwnd)
    state=(c.c_ubyte*256)()
    state[18]=state[164]=128*alt
    state[17]=state[162]=128*ctrl
    state[16]=state[160]=128*shift
    msg=260 if alt and not ctrl else 256
    flags=1|(u.MapVirtualKeyW(vk,0)<<16)|(alt<<29)|(repeat<<30)|((33<=vk<=40)<<24)
    assert u.SetKeyboardState(state)
    try:
        assert u.PostMessageW(hwnd,msg,vk,flags)
        time.sleep(.16)
    finally:
        assert u.SetKeyboardState((c.c_ubyte*256)())
    u.PostMessageW(hwnd,msg+1,vk,flags|0xc0000000)
    time.sleep(.05)

def current(index):
    p.wait_for(lambda:paths[index].name in label(main),4)

def command(n):
    u.PostMessageW(main,273,n,0)
    time.sleep(.18)

def options():
    command(900)
    sheet=p.wait_for(lambda:next((hw for hw in handles(p.pid) if hw!=main and
        any(cls(h)=='SysTabControl32' for h in handles(p.pid,hw))),None),4)
    assert send(sheet,0x400+101,8,None)
    page=p.wait_for(lambda:next((h for h in handles(p.pid,sheet) if get(h,6431)),None),4)
    return sheet,page

def start():
    global main,view
    main,view=p.wait_for(lambda:list_ready(p,6))
    assert u.AttachThreadInput(k.GetCurrentThreadId(),p.tid,1)
    u.SetActiveWindow(main)
    focus(view)

def stop():
    assert u.AttachThreadInput(k.GetCurrentThreadId(),p.tid,0)
    close_manager(p,main,1)

def click(button):
    assert u.PostMessageW(button,245,0,0)
    time.sleep(.09)

def finish(ok=True):
    click(get(sheet,1 if ok else 2))
    p.wait_for(lambda:not u.IsWindow(sheet),4)
    time.sleep(.12)

def menu_text():
    menu=u.GetMenu(main)
    for i in range(u.GetMenuItemCount(menu)):
        sub=u.GetSubMenu(menu,i)
        if sub and u.GetMenuState(sub,741,0)!=-1:
            send(main,0x117,sub,i)
            result=[]
            for cmd in (741,742):
                buf=c.create_unicode_buffer(140)
                assert u.GetMenuStringW(sub,cmd,buf,140,0)
                result.append(buf.value)
            return result
    raise AssertionError('View menu not found')

def verify_warning():
    click(get(sheet,1))
    alert=p.wait_for(lambda:next((h for h in handles(p.pid) if h not in (sheet,main)
                         and get(h,65535) and get(h,20)),None),3)
    click(get(alert,1) or get(alert,2))
    assert u.IsWindow(sheet)

def count(hw):
    return send(hw,0x1004,0,None)

def field(i):
    return get(page,i)

def checked(i):
    return send(field(i),240,0,None)

with Process(managers[1],paths[1]) as p:
    start()
    assert [x.split('\t')[-1] for x in menu_text()]==['Alt+↑','Alt+↓']
    press(view,38,alt=True)
    current(0)
    press(view,38,alt=True)
    current(0)
    press(view,40,alt=True)
    current(1)
    press(view,40,alt=True,repeat=True)
    press(view,34,alt=True)
    current(1)
    assert count(view)==6
    print('PASS default arrows, boundaries, no repeat, no legacy binding',flush=True)
    command(732)
    other=next(h for h in lists() if h!=view)
    assert all('\t' not in x for x in menu_text())
    press(view,40,alt=True)
    assert count(view)==6
    press(view,38,alt=True)
    p.wait_for(lambda:count(other)==6,3)
    assert count(view)==6
    sheet,page=options()
    assert checked(6431) and not checked(6432)
    click(field(6432))
    finish()
    press(view,40,alt=True)
    p.wait_for(lambda:count(view)==7,3)
    assert count(other)==6
    press(other,38,alt=True)
    p.wait_for(lambda:count(other)==5,3)
    assert count(view)==7
    focus(view)
    command(732)
    current(2)
    print('PASS dual default keeps sync, opt-in switches only focused pane',flush=True)
    sheet,page=options()
    click(field(6431))
    assert not u.IsWindowEnabled(field(6435)) and not u.IsWindowEnabled(field(6432))
    finish()
    press(view,38,alt=True)
    current(2)
    assert all('\t' not in x for x in menu_text())
    command(741)
    current(1)
    sheet,page=options()
    assert not checked(6431)
    click(field(6437))
    assert checked(6431) and not checked(6432)
    press(field(6435),33,alt=True)
    press(field(6436),33,alt=True)
    verify_warning()
    press(field(6436),34,ctrl=True)
    verify_warning()
    press(field(6436),34,alt=True)
    finish()
    assert [x.split('\t')[-1] for x in menu_text()]==['Alt+PgUp','Alt+PgDn']
    press(view,38,alt=True)
    current(1)
    press(view,33,alt=True)
    current(0)
    press(view,34,alt=True)
    current(1)
    print('PASS off, manual menu, duplicate/reserved key checks, custom bindings',flush=True)
    stop()

with Process(managers[1],paths[1]) as p:
    start()
    press(view,33,alt=True)
    current(0)
    sheet,page=options()
    click(field(6437))
    finish(False)
    press(view,34,alt=True)
    current(1)
    sheet,page=options()
    press(field(6435),8)
    assert send(field(6435),0x402,0,None)==0
    finish()
    press(view,33,alt=True)
    current(1)
    assert '\t' not in menu_text()[0]
    sheet,page=options()
    click(field(6437))
    finish()
    press(view,40,alt=True)
    current(2)
    print('PASS restart, cancel, clear one direction, reset and immediate update',flush=True)
    sheet,page=options()
    press(field(6435),38,ctrl=True)
    press(field(6436),40,ctrl=True)
    finish()
    address=next(h for h in handles(p.pid,main) if cls(h)=='Edit' and u.IsWindowVisible(h))
    press(address,38,ctrl=True)
    current(2)
    press(view,38,alt=True)
    current(2)
    press(view,38,ctrl=True)
    current(1)
    press(view,40,ctrl=True)
    current(2)
    print('PASS Ctrl+arrows and address bar focus exclusion',flush=True)
    stop()
remove_generated(app)
remove_generated(folder)
