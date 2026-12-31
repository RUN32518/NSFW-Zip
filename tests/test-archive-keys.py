"""Send key messages to a disposable portable manager on a private desktop."""
import runpy
import sys
import winreg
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

def status_bar(hw):
    return next(h for h in handles(p.pid,u.GetParent(hw)) if cls(h)=='msctls_statusbar32')

def notice(hw):
    bar=status_bar(hw)
    return label(bar) if send(bar,0x40e,0,None) else ''  # SB_ISSIMPLE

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
    press(other,38,alt=True)
    assert notice(other) and not notice(view)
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
    sheet,page=options()
    press(field(6435),ord('F'),ctrl=True)
    finish()
    isolation.verify()
    panel=u.GetParent(view)
    press(view,ord('F'),ctrl=True)
    current(1)
    assert not get(panel,6440)
    command(743)
    edit=get(panel,6440)
    assert edit and u.GetFocus()==edit
    press(get(panel,6441),ord('F'),ctrl=True)
    assert u.GetFocus()==edit
    current(1)
    press(edit,27)
    print('PASS custom Ctrl+F switches from list, View menu and search controls still search',flush=True)

    command(732)
    other=next(h for h in lists() if h!=view)
    press(view,38,alt=True)
    p.wait_for(lambda:count(other)==6,3)
    # Dual-pane archive shortcuts are off. Ctrl+F now opens search in either pane.
    press(other,ord('F'),ctrl=True)
    other_edit=get(u.GetParent(other),6440)
    assert other_edit and u.GetFocus()==other_edit
    for ident in (6441,6442,6443,6444):
        press(view,ord('F'),ctrl=True)
        assert get(panel,6440)
        press(view,9)
        assert u.GetFocus()==other
        press(get(panel,ident),27)
        assert not get(panel,6440) and u.GetFocus()==view and u.IsWindow(other_edit)
    press(other_edit,27)
    assert not u.IsWindow(other_edit) and u.GetFocus()==other
    print('PASS dual-pane Tab and independent Escape after changing search focus',flush=True)
    stop()

def position():
    # Top row, focus, selected row and selection count.
    return (label(main),count(view),send(view,0x1027,0,None),send(view,0x100c,-1,1),
            send(view,0x100c,-1,2),send(view,0x1032,0,None))

def boundary(previous,menu,expected):
    before=position()
    if menu:command(741 if previous else 742)
    else:press(view,38 if previous else 40,alt=True)
    assert u.IsWindowEnabled(main) and u.GetFocus()==view and before==position()
    assert notice(view)==expected,(notice(view),expected)

solo=work/'single'
solo.mkdir()
only=solo/'only.zip'
with zipfile.ZipFile(only,'w') as out:
    for i in range(145):out.writestr(f'{i}.txt','ok')
(solo/'folder.zip').mkdir()
(solo/'000.txt').write_bytes(b'')
(solo/'z.part02.rar').write_bytes(b'')
for lang,first,last,single in (
        ('zh-cn','已是第一个压缩包','已是最后一个压缩包','当前目录没有其他压缩包'),
        ('en','Already at the first archive','Already at the last archive','No other archives in this folder')):
    profile=isolation.copy_portable(work/('edges-'+lang))
    hive=isolation.open_hive(profile/'Config/Settings.dat')
    try:
        with winreg.CreateKey(hive.value,r'Software\NSFW-Zip') as key:
            winreg.SetValueEx(key,'Lang',0,winreg.REG_SZ,lang)
    finally:winreg.CloseKey(hive.value)
    isolation.verify()
    with Process(profile/'NSFW-Zip.exe',paths[1]) as p:
        start()
        for previous,expected in ((True,first),(False,last)):
            for menu in (False,True):
                command(741 if previous else 742)
                current(0 if previous else 2)
                assert not notice(view)
                boundary(previous,menu,expected)
                command(742 if previous else 741)
                current(1)
                assert not notice(view)
        stop()
    print('PASS',lang,'first and last via keys and menu, reverse clears notice',flush=True)
    with Process(profile/'NSFW-Zip.exe',only) as p:
        main,view=p.wait_for(lambda:list_ready(p,145),6)
        assert u.AttachThreadInput(k.GetCurrentThreadId(),p.tid,1)
        u.SetActiveWindow(main)
        u.ShowWindow(main,9)
        u.MoveWindow(main,0,0,950,580,True)
        command(703)
        press(view,35)
        assert position()[2]>0 and position()[-1]==1
        bar=status_bar(view)
        boundary(True,False,single)
        time.sleep(1)
        boundary(False,True,single)
        press(view,38,shift=True)
        time.sleep(.8)
        assert notice(view)==single and position()[-1]==2
        p.wait_for(lambda:not notice(view),2)
        assert '2 / 145' in label(bar),label(bar)
        boundary(True,True,single)
        command(743)
        edit=get(u.GetParent(view),6440)
        assert edit and not notice(view)
        assert send(edit,12,0,c.c_wchar_p('144.txt'))
        p.wait_for(lambda:count(view)==1,3)
        focus(view)
        previous_status=label(bar)
        boundary(False,False,single)
        p.wait_for(lambda:not notice(view),3)
        assert label(bar)==previous_status and count(view)==1
        boundary(True,True,single)
        assert send(edit,12,0,c.c_wchar_p('*.txt'))
        assert not notice(view)
        p.wait_for(lambda:count(view)==145,3)
        stop()
    print('PASS',lang,'only archive, scroll, repeated notice, latest selection and search',flush=True)
    remove_generated(profile)
remove_generated(solo)
remove_generated(app)
remove_generated(folder)
