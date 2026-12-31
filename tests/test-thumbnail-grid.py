"""Dense icon pages in a private 96 DPI portable manager. Only sample list pixels."""
import os
import runpy
import sys
import winreg
from pathlib import Path

sys.argv.append('--portable-only')
globals().update({n:v for n,v in runpy.run_path(str(Path(__file__).with_name('benchmark-desktop.py'))).items()
                  if not n.startswith('__')})
# Apply 100% scaling only to our manager processes and the observing thread.
os.environ['__COMPAT_LAYER']='DPIUNAWARE'
assert u.SetThreadDpiAwarenessContext(c.c_void_p(-1))
gdi=c.windll.gdi32

def sample(i):
    marker=bytes([20+i%200,40+i//200,209])
    size=16*16*3
    return struct.pack('<2sIHHIIiiHHIIiiII',b'BM',54+size,0,0,54,40,16,16,1,24,0,size,0,0,0,0)+marker*256

def visible(view):
    rect=w.RECT()
    assert u.GetClientRect(view,c.byref(rect))
    width,height=rect.right,rect.bottom
    dc=u.GetDC(view)
    mem=gdi.CreateCompatibleDC(dc)
    image=gdi.CreateCompatibleBitmap(dc,width,height)
    old=gdi.SelectObject(mem,image)
    try:
        # PW_CLIENTONLY paints the entire grid even beyond the physical monitor.
        assert u.PrintWindow(view,mem,1)
        gdi.SelectObject(mem,old)
        n=width*height*4
        buf=c.create_string_buffer(n)
        desc=struct.pack('<IiiHHIIiiII',40,width,-height,1,32,0,n,0,0,0,0)
        assert gdi.GetDIBits(mem,image,0,height,buf,desc,0)==height
        result=set()
        raw=buf.raw
        for y in range(8,height,24):
            for x in range(8,width,24):
                pos=(y*width+x)*4
                b,g,r=raw[pos:pos+3]
                if r==209 and 20<=b<220 and 40<=g<60 and raw[pos:pos+3]==raw[pos+4:pos+7]:
                    result.add((g-40)*200+b-20)
        return result
    finally:
        gdi.SelectObject(mem,old)
        gdi.DeleteObject(image)
        gdi.DeleteDC(mem)
        u.ReleaseDC(view,dc)

def check(view,expected):
    deadline=now()+12
    while now()<deadline:
        time.sleep(.25)
        missing=expected-visible(view)
        if not missing:
            time.sleep(.25)
            missing=expected-visible(view)
            if not missing:return
    raise AssertionError(('missing images',len(missing),sorted(missing)[:10]))

def grid(name,count,text=0):
    path=work/(name+'.zip')
    with zipfile.ZipFile(path,'w') as z:
        for i in range(text):z.writestr(f'{i:04}.txt',b'text')
        for i in range(text,count):z.writestr(f'{i:04}.bmp',sample(i))
    profile=isolation.copy_portable(work/name)
    hive=isolation.open_hive(profile/'Config/Settings.dat')
    try:
        with winreg.CreateKey(hive.value,r'Software\NSFW-Zip') as key,winreg.CreateKey(key,'FM') as fm:
            winreg.SetValueEx(key,'ThumbnailSize',0,winreg.REG_DWORD,64)
            winreg.SetValueEx(fm,'ListMode',0,winreg.REG_DWORD,3)
    finally:winreg.CloseKey(hive.value)
    isolation.verify()
    with Process(profile/'NSFW-Zip.exe',path) as p:
        main,view=p.wait_for(lambda:list_ready(p,count))
        assert u.GetDpiForWindow(view)==96
        def resize(width,height):
            # Icon positions can persist across resizes. Enter large icons at
            # the new width so the test measures the intended number of rows.
            send(main,273,703,None)
            # Ignore the desktop work area when sizing our private test window.
            assert u.SetWindowPos(main,0,0,0,width,height,0x414)
            send(main,273,700,None)
            assert send(view,0x1033,0,None)==96+(112<<16)  # LVM_GETITEMSPACING
        resize(3840,2160)
        assert send(view,0x10b6,679,None)  # LVM_ISITEMVISIBLE
        if count<=680:
            check(view,set(range(text,count)))
        else:
            check(view,set(range(600)))
            assert send(view,0x1013,count-1,None)  # LVM_ENSUREVISIBLE
            check(view,set(range(count-600,count)))
            resize(1080,720)
            assert send(view,0x1013,0,None)
            check(view,set(range(30)))
            resize(3840,2160)
            check(view,set(range(600)))
        close_manager(p,main,1)
    assert not (profile/'Config/Passwords.dat').exists()
    isolation.verify()
    print('PASS',name,flush=True)

grid('dense',680)
grid('mixed',680,500)
grid('scroll-resize',1560)
