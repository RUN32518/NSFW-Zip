"""Private portable manager with synthetic panel archives. Never print password fields."""
import runpy
import zipfile
from contextlib import contextmanager
from ctypes import wintypes as wt
from pathlib import Path

globals().update({k:v for k,v in runpy.run_path(str(Path(__file__).with_name('test-credentials.py'))).items() if not k.startswith('__')})
isolation.require(vault==APP/'Config'/'Passwords.dat' and not vault.exists(),'Fresh test vault required')
user.SetProcessDPIAware()
gdi=c.windll.gdi32
color=bytes((25,41,212))
size=80*80*3
bmp=struct.pack('<2sIHHIIiiHHIIiiII',b'BM',54+size,0,0,54,40,80,80,1,24,0,size,0,0,0,0)+color*6400
protected='中文'+secrets.token_hex(6)
left=make('left','red.bmp',pw=protected.encode('gbk'),data=bmp)
right=make('right','red.bmp',pw=protected.encode(),data=bmp)
seven=OUT/'other.7z'
with py7zr.SevenZipFile(seven,'w',password=other) as arc:arc.writestr(bmp,'image.bmp')
key=profile_key()
fm=winreg.CreateKey(key,'FM')
winreg.SetValueEx(key,'Lang',0,1,'zh-cn')
winreg.SetValueEx(key,'PasswordCP',0,4,65001)
winreg.SetValueEx(key,'UseHoneyview',0,4,0)
isolation.verify()

def wait(fn):
    for _ in range(110):
        result=fn()
        if result:return result
        time.sleep(.04)
    raise AssertionError('timed out waiting for test UI')

def items(parent,ident):
    result=[]
    @enum
    def child(w,_):
        name=c.create_unicode_buffer(100)
        user.GetClassNameW(w,name,100)
        if user.IsWindowVisible(w) and (user.GetDlgCtrlID(w)==ident or name.value==ident):
            result.append(w)
        return 1
    user.EnumChildWindows(parent,child,0)
    return result

def view(panel):
    return items(panel,'SysListView32')[0]

def focus(panel):
    user.SetFocus(view(panel))
    assert user.GetFocus()==view(panel)

def button(panel,i):
    return wait(lambda:items(panel,i))[0]

def large(panel):
    focus(panel)
    user.PostMessageW(button(panel,6383),245,0,0)
    time.sleep(.25)

def prompt(panel):
    focus(panel)
    user.PostMessageW(button(panel,6384),245,0,0)
    return wait_for(proc.pid,lambda h:get(h,6312) and get(h,120))

def info(dialog):
    combo=get(dialog,6307)
    index=send(combo,0x147,0,None)
    return Path(label(get(dialog,6312))),bool(user.IsWindowVisible(combo)),send(combo,0x150,index,None)

def respond(dialog,pw=None,cp=None):
    if cp is not None:choose(dialog,6307,cp)
    if pw is not None:put(get(dialog,120),pw)
    click(dialog,1 if pw is not None else 2)
    wait(lambda:not user.IsWindow(dialog))
    time.sleep(.35)

@contextmanager
def manager(path,path2=None):
    global main,proc
    for name in ['Panels','PanelPath0','PanelPath1','ListMode']:
        try:winreg.DeleteValue(fm,name)
        except FileNotFoundError:pass
    if path2:winreg.SetValueEx(fm,'PanelPath1',0,1,str(path2)+chr(92))
    isolation.verify()
    proc=subprocess.Popen([APP/'NSFW-Zip.exe',path],cwd=OUT)
    main=None
    attached=False
    try:
        main=wait_for(proc.pid,lambda h:path.name in label(h) and items(h,6383))
        time.sleep(.2)
        tid=user.GetWindowThreadProcessId(main,None)
        thread=c.windll.kernel32.GetCurrentThreadId()
        attached=user.AttachThreadInput(thread,tid,True)
        assert attached
        user.SetActiveWindow(main)
        first=user.GetParent(items(main,6383)[0])
        focus(first)
        if path2:
            click(main,732)
            second=wait(lambda:next((user.GetParent(h) for h in items(main,6383) if user.GetParent(h)!=first),None))
            time.sleep(.2)
            yield first,second
        else:yield first
    finally:
        if attached:user.AttachThreadInput(thread,tid,False)
        if main:user.PostMessageW(main,16,0,0)
        try:proc.wait(3)
        except subprocess.TimeoutExpired:proc.kill();proc.wait()
        isolation.verify()
    assert proc.returncode==0

def pixels(panel):
    # Count only the synthetic marker in the file list, never capture the dialog.
    w=view(panel)
    rect=wt.RECT()
    user.GetClientRect(w,c.byref(rect))
    width,height=rect.right,rect.bottom
    dc=user.GetDC(w)
    mem=gdi.CreateCompatibleDC(dc)
    image=gdi.CreateCompatibleBitmap(dc,width,height)
    old=gdi.SelectObject(mem,image)
    try:
        assert user.PrintWindow(w,mem,3)
        n=width*height*4
        buf=c.create_string_buffer(n)
        desc=struct.pack('<IiiHHIIiiII',40,width,height,1,32,0,n,0,0,0,0)
        assert gdi.GetDIBits(mem,image,0,height,buf,desc,0)
        return buf.raw.count(color)
    finally:
        gdi.SelectObject(mem,old)
        gdi.DeleteObject(image)
        gdi.DeleteDC(mem)
        user.ReleaseDC(w,dc)

def press(panel,key):
    focus(panel)
    user.PostMessageW(view(panel),256,key,0)
    user.PostMessageW(view(panel),257,key,0)
    time.sleep(.4)

def check(dialog,path,cp):
    name,visible,encoding=info(dialog)
    assert name==path and visible==(cp is not None), (name,visible)
    if visible:assert encoding==cp,(name,encoding)
    return dialog

def test_prompt(panel):
    focus(panel)
    click(main,1072) # Test the active panel
    return wait_for(proc.pid,lambda h:get(h,6312) and get(h,120))

with manager(left,seven) as (a,b):
    large(a)
    large(b)
    respond(check(prompt(a),left,65001),cp=936)
    respond(check(test_prompt(b),seven,None))
    respond(check(prompt(a),left,65001),protected,936)
    wait(lambda:pixels(a)>100)
    respond(check(prompt(b),seven,None),other)
    wait(lambda:pixels(b)>100)
print('PASS ZIP and 7z prompts, cancellation and decryption')

with manager(seven,right) as (a,b):
    large(a)
    large(b)
    respond(check(prompt(a),seven,None),other)
    wait(lambda:pixels(a)>100)
    respond(check(test_prompt(b),right,65001))
print('PASS 7z on the left and ZIP on the right')

with manager(left,right) as (a,b):
    large(a)
    large(b)
    respond(check(prompt(a),left,65001),other,936)
    def dismiss_error():
        for w in windows(proc.pid):
            if w!=main and user.IsWindowEnabled(w) and ((get(w,20) and get(w,65535)) or '关闭' in label(get(w,2))):
                user.PostMessageW(w,16,0,0)
        return user.IsWindowEnabled(main)
    wait(dismiss_error)
    assert pixels(a)<100 and items(a,6384)
    respond(check(prompt(a),left,65001),protected,936)
    wait(lambda:pixels(a)>100)
    respond(check(prompt(b),right,65001),protected)
    wait(lambda:pixels(b)>100)
    before=pixels(a)
    assert before>100
    focus(a)
    send(view(a),0x20a,(120<<16)|8,None)
    wait(lambda:pixels(a)>before)
    assert pixels(b)>100
    # Reopen this ZIP via the filename encoding menu. Check the retained
    # password encoding explicitly, before a cached password can mask a bug.
    click(main,1073)
    popup=wait_for(proc.pid,lambda h:send(h,0x1e1,0,None))
    menu=send(popup,0x1e1,0,None)
    for _ in range(12):
        if user.GetMenuState(menu,5,0x400)&128:break  # Shift-JIS filename, GBK password
        assert user.PostMessageW(popup,256,40,0x1500001)
        time.sleep(.095)
    else:raise AssertionError('filename encoding menu')
    assert user.PostMessageW(popup,256,13,0x1c0001)
    wait(lambda:not user.IsWindow(popup))
    respond(check(prompt(a),left,936),protected)
    wait(lambda:pixels(a)>100)
print('PASS wrong password, GBK and UTF-8 ZIP zoom and filename encoding change')

outer=make('outer','red.bmp',pw=protected.encode('gbk'),data=bmp)
with zipfile.ZipFile(outer,'a') as z:z.writestr('inner.7z',seven.read_bytes())
with manager(outer) as a:
    large(a)
    press(a,36)
    click(main,541)
    wait(lambda:'inner.7z' in label(main))
    respond(check(test_prompt(a),outer/'inner.7z',None))
    press(a,8)
    wait(lambda:'inner.7z' not in label(main))
    respond(check(prompt(a),outer,65001),protected,936)
    wait(lambda:pixels(a)>100)
    press(a,36)
    click(main,541)
    wait(lambda:'inner.7z' in label(main))
    press(a,8)
    wait(lambda:'inner.7z' not in label(main) and pixels(a)>100)
print('PASS nested archive prompts and restored outer ZIP thumbnails')
assert winreg.QueryValueEx(key,'PasswordCP')[0]==65001
assert not vault.exists()
isolation.verify()
