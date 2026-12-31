"""Exercise native thumbnail rendering on a disposable portable profile."""
import runpy
import secrets
import zlib
import os
from pathlib import Path
os.environ["NSFW_TEST_PORTABLE"] = "1"
globals().update({k:v for k,v in runpy.run_path(str(Path(__file__).with_name("test-extraction.py"))).items() if not k.startswith("__")})
from ctypes import wintypes as wt

user.SetProcessDPIAware()
gdi = c.windll.gdi32
secret = secrets.token_hex(12)
colors = [bytes((25, 41, 212)), bytes((229, 141, 32)), bytes((24, 187, 67))]
for i, color in enumerate(colors):
    w,h = [(80,80), (120,60), (60,120)][i]
    size = w*h*3
    (OUT/f'{i}.bmp').write_bytes(struct.pack('<2sIHHIIiiHHIIiiII', b'BM',54+size,0,0,54,40,w,h,1,24,0,size,0,0,0,0) + color*(w*h))
(OUT/'broken.bmp').write_bytes(b"bad image")
with profile_key() as key:
    winreg.SetValueEx(key, 'Lang', 0, winreg.REG_SZ, 'zh-cn')

def wait(fn):
    for _ in range(80):
        result = fn()
        if result:
            return result
        time.sleep(.06)
    raise AssertionError((fn, proc.poll(), [label(w) for w in windows(proc.pid)]))

def ctl(hwnd, ident):
    matches = []
    @enum
    def child(w,_):
        name = c.create_unicode_buffer(100)
        user.GetClassNameW(w, name, 100)
        if (user.GetDlgCtrlID(w) == ident or name.value == ident) and user.IsWindowVisible(w):
            matches.append(w)
        return 1
    user.EnumChildWindows(hwnd, child, 0)
    return matches[0] if matches else None

def capture(w, file=None, orientation=False):
    rect = wt.RECT()
    user.GetClientRect(w,c.byref(rect))
    width,height = rect.right,rect.bottom
    assert width>0 and height>0, (width,height)
    dc = user.GetDC(w)
    mem = gdi.CreateCompatibleDC(dc)
    bmp = gdi.CreateCompatibleBitmap(dc,width,height)
    old = gdi.SelectObject(mem,bmp)
    try:
        assert user.PrintWindow(w,mem,3)
        size=width*height*4
        buf=c.create_string_buffer(size)
        info=struct.pack('<IiiHHIIiiII',40,width,height,1,32,0,size,0,0,0,0)
        assert gdi.GetDIBits(mem,bmp,0,height,buf,info,0)
        if orientation:
            # The generated TIFF has red at the left and blue at the right.
            # Orientation 6 must render red above blue, not side-by-side.
            top=buf.raw.find(colors[0])
            bottom=buf.raw.find(colors[1])
            return top>=0 and bottom>=0 and top-bottom>width*4*8
        if file:
            (OUT/file).write_bytes(struct.pack('<2sIHHI',b'BM',54+size,0,0,54)+info+buf.raw)
        return [buf.raw.count(color) for color in colors]
    finally:
        gdi.SelectObject(mem,old)
        gdi.DeleteObject(bmp)
        gdi.DeleteDC(mem)
        user.ReleaseDC(w,dc)

def prompt(action, password):
    action()
    dialog=wait(lambda: next((w for w in windows(proc.pid) if get(w,6311)), None))
    if password is not None:
        send(get(dialog,120),12,0,c.c_wchar_p(password))
    user.PostMessageW(dialog,273,2 if password is None else 1,0)
    wait(lambda:not user.IsWindow(dialog))
    time.sleep(.22)

def tip(panel,row,restart=False):
    # Only the verified preview-engine build answers this test message.
    assert send(panel,0x8000+821,row,int(restart))
    text=label(panel)
    assert text.startswith('Sample')
    return text[6:].strip()

def check_tips(lang):
    global proc
    english=lang=='en'
    path=OUT/(lang+'-tips.zip')
    def chunk(kind,data):
        return struct.pack('>I',len(data))+kind+data+struct.pack('>I',zlib.crc32(kind+data))
    # Valid one-bit grayscale PNG just above 64 million pixels.
    dimensions=(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',8001,8000,1,0,0,0,0))+
                chunk(b'IDAT',zlib.compress(bytes(1002*8000)))+chunk(b'IEND',b''))
    with zipfile.ZipFile(path,'w',zipfile.ZIP_DEFLATED) as z:
        z.write(OUT/'0.bmp','0.bmp')
        z.writestr('1.bmp',bytes((32<<20)+1))
        z.writestr('2.png',dimensions)
        z.writestr('3.bmp',b'unrecognized')
        z.writestr('4.bmp',b'')
        z.writestr('5.txt',b'ordinary file')
    with profile_key() as key:
        winreg.SetValueEx(key,'Lang',0,winreg.REG_SZ,lang)
    isolation.verify()
    proc=subprocess.Popen([APP/'NSFW-Zip.exe',path],cwd=OUT)
    main=None
    try:
        main=wait(lambda:next((w for w in windows(proc.pid) if str(path) in label(w)),None))
        panel=user.GetParent(wait(lambda:ctl(main,6383)))
        view=ctl(panel,'SysListView32')
        send(main,273,700,None)
        assert send(view,0x1037,0,None)&0x400  # LVS_EX_INFOTIP
        start=send(view,0x1004,0,None)-6
        assert start in (0,1)
        assert ('Loading' if english else '正在加载') in tip(panel,start,True)
        wait(lambda:capture(view)[0]>400 and ('Failed' if english else '加载失败') in tip(panel,start+4))
        reasons=[tip(panel,start+i) for i in range(6)]
        assert not reasons[0] and not reasons[5],reasons
        expected=['32 MiB','dimensions','unsupported','Failed'] if english else ['32 MiB','尺寸','不支持','加载失败']
        assert all(x in y for x,y in zip(expected,reasons[1:5])),reasons
        send(main,273,703,None)
        assert not send(view,0x1037,0,None)&0x400 and not tip(panel,start+1)
        send(main,273,700,None)
        assert tip(panel,start+1)==reasons[1]
        assert not (config/'Passwords.dat').exists()
    finally:
        if main:user.PostMessageW(main,16,0,0)
        try:proc.wait(4)
        except subprocess.TimeoutExpired:proc.kill();proc.wait()
        isolation.verify()
    assert proc.returncode==0
    print('PASS thumbnail infotips',lang,flush=True)

def oriented_tiff():
    # One RGB strip, 96 by 32, EXIF orientation 6 (clockwise 90 degrees).
    offset=8+2+11*12+4
    tags=[(256,4,1,96),(257,4,1,32),(258,3,3,offset),(259,3,1,1),
          (262,3,1,2),(273,4,1,offset+6),(274,3,1,6),(277,3,1,3),
          (278,4,1,32),(279,4,1,96*32*3),(284,3,1,1)]
    return (b'II'+struct.pack('<HIH',42,8,len(tags))+
            b''.join(struct.pack('<HHII',*t) for t in tags)+struct.pack('<IHHH',0,8,8,8)+
            ((colors[0][::-1]*32+colors[2][::-1]*32+colors[1][::-1]*32)*32))

def exercise(name, args):
    global proc
    path=OUT/name
    if name=='orientation.zip':
        with zipfile.ZipFile(path,'w') as z:
            z.writestr('oriented.tif',oriented_tiff())
    elif name=='pages.zip':
        def chunk(kind, data):
            return struct.pack('>I',len(data))+kind+data+struct.pack('>I',zlib.crc32(kind+data))
        def png(color):
            return (b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',48,48,8,2,0,0,0))+
                    chunk(b'IDAT',zlib.compress((b'\0'+color[::-1]*48)*48))+chunk(b'IEND',b''))
        with zipfile.ZipFile(path,'w',zipfile.ZIP_DEFLATED) as z:
            for i in range(650):
                z.writestr(f'{i:04d}.png',png(colors[i%3]))
    else:
        subprocess.run([APP/'7z.exe','a',*args,path,'0.bmp','1.bmp','2.bmp','broken.bmp'],cwd=OUT,check=True,
                       input=((secret+'\n')*2).encode() if '-p' in args else None,
                       stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL,timeout=20)
    proc=subprocess.Popen([APP/'NSFW-Zip.exe',path],cwd=OUT)
    main=None
    try:
        if '-mhe=on' in args:
            prompt(lambda:None, secret)
        main=wait(lambda: next((w for w in windows(proc.pid) if str(path) in label(w)),None))
        time.sleep(.25)
        large=wait(lambda:ctl(main,6383))
        details=ctl(main,6382)
        panel=user.GetParent(large)
        view=ctl(panel,'SysListView32')
        assert view and details
        assert label(large)=='查看大图标 (Ctrl+Shift+1)' and label(details)=='查看详情 (Ctrl+Shift+4)'
        def change(button, mode):
            send(button,245,0,None)
            wait(lambda:user.GetWindowLongW(view,-16)&3==mode)
            time.sleep(.16)
        change(details,1)
        original=send(view,0x1002,0,None)
        change(large,0)
        assert send(view,0x1002,0,None)!=original
        if name=='plain.zip':
            def preview_options():
                user.PostMessageW(main,273,900,0)
                sheet=wait(lambda:next((w for w in windows(proc.pid) if w!=main and 'NSFW-Zip' in label(w)),None))
                time.sleep(.25)
                assert send(sheet,0x400+101,8,None)
                wait(lambda:ctl(sheet,6379))
                return sheet
            sheet=preview_options()
            assert send(ctl(sheet,6373),240,0,None) and not user.IsWindowEnabled(ctl(sheet,6375))
            user.PostMessageW(sheet,273,2,0)
            wait(lambda:not user.IsWindow(sheet))
            result=subprocess.run([APP/'NSFW-Zip.exe','--detect-honeyview'],timeout=5)
            assert result.returncode in (0,1)
            detected=int(result.returncode==0)
            with profile_key() as key:
                winreg.SetValueEx(key,'HoneyviewDetected',0,winreg.REG_DWORD,detected)
            sheet=preview_options()
            limit=ctl(sheet,6379)
            tree=ctl(sheet,6380)
            native=ctl(sheet,6373)
            honey=ctl(sheet,6374)
            assert label(limit)=='6' and send(tree,240,0,None)
            assert send(honey,240,0,None)==detected and send(native,240,0,None)==1-detected
            assert bool(user.IsWindowEnabled(ctl(sheet,6375)))==bool(detected)
            print('PASS installer viewer detection',detected,flush=True)
            send(honey,245,0,None)
            assert user.IsWindowEnabled(ctl(sheet,6375))
            send(native,245,0,None)
            send(limit,12,0,c.c_wchar_p('12'))
            send(tree,245,0,None)
            if os.environ.get('NSFW_THUMB_CAPTURE'):
                time.sleep(.35)
                capture(user.GetParent(limit),'options.bmp')
            user.PostMessageW(sheet,273,1,0)
            wait(lambda:not user.IsWindow(sheet))
            with profile_key() as key:
                for opt,value in [('MenuPreviewLimit',12),('MenuPreviewTree',0),('UseHoneyview',0)]:
                    assert winreg.QueryValueEx(key,opt)[0]==value
            sheet=preview_options()
            assert send(ctl(sheet,6373),240,0,None) and not send(ctl(sheet,6374),240,0,None)
            user.PostMessageW(sheet,273,2,0)
            wait(lambda:not user.IsWindow(sheet))
            print('PASS default viewer, preview options and persistence',flush=True)
        if args and '-mhe=on' not in args:
            unlock=wait(lambda:ctl(main,6384))
            assert max(capture(view))<100
            def click():
                user.PostMessageW(unlock,245,0,0)
            prompt(click,None)
            assert max(capture(view))<100 and ctl(main,6384)
            if name=='secure.zip':
                prompt(click,secret+'wrong')
                # The result dialog can appear before the progress owner is disabled.
                def dismiss_error():
                    for w in windows(proc.pid):
                        if w==main or not user.IsWindowEnabled(w):continue
                        if (get(w,20) and get(w,65535)) or '关闭' in label(get(w,2)):
                            user.PostMessageW(w,16,0,0)
                    return user.IsWindowEnabled(main)
                wait(dismiss_error)
                assert max(capture(view))<100 and ctl(main,6384)
            if name=='double-click.zip':
                assert '解锁缩略图' in tip(panel,0)
                send(main,273,743,None)
                query=get(panel,6440)
                assert query and send(query,12,0,c.c_wchar_p('1.bmp'))
                wait(lambda:send(view,0x1004,0,None)==1)
                def activate():
                    pos=36*65536+50
                    for msg in (513,514,515,514):
                        user.PostMessageW(view,msg,1 if msg in (513,515) else 0,pos)
                prompt(activate,secret)
                send(get(panel,6444),245,0,None)
                # Remove selection tint before comparing image pixels.
                for msg in (513,514):
                    user.PostMessageW(view,msg,int(msg==513),320*65536+12)
            else:
                prompt(click,secret)
        time.sleep(.5)
        if os.environ.get('NSFW_THUMB_CAPTURE'):
            capture(panel,name+'-panel.bmp')
        wait(lambda:min(capture(view))>400)
        assert not ctl(main,6384)
        if name=='double-click.zip':assert not tip(panel,0)
        if name=='orientation.zip':
            assert capture(view,orientation=True)
            print('PASS TIFF orientation 6',flush=True)
        if name=='plain.zip':
            previous=capture(view)[0]
            previous_size=64
            for direction,size in [(-1,32),(-1,16),(-1,16),(1,32),(1,64),(1,128),(1,256),(1,256),(-1,128),(-1,64)]:
                send(view,0x20a,((direction*120 & 65535)<<16)|8,None)
                with profile_key() as key:
                    assert winreg.QueryValueEx(key,'ThumbnailSize')[0]==size
                # PrintWindow may still return the preceding zoom level before
                # the worker paints the new bitmap. Only a clamped step can
                # legitimately keep the preceding marker area.
                def zoomed():
                    area=capture(view)[0]
                    if area>100 and (size==previous_size or area!=previous):
                        return area
                pixels=wait(zoomed)
                if size==128:
                    change(details,1)
                    change(large,0)
                    wait(lambda:capture(view)[0]==pixels)
                if size==previous_size:
                    assert pixels==previous,(size,previous,pixels)
                else:
                    assert (pixels>previous)==(direction>0),(size,previous,pixels)
                previous,previous_size=pixels,size
            print('PASS Ctrl+wheel, size limits, persistence and details toggle',flush=True)
        if name=='pages.zip':
            for key in (35,36,35,36,35,36):
                user.PostMessageW(view,256,key,0)
                user.PostMessageW(view,257,key,0)
            for key in (35,36):
                user.PostMessageW(view,256,key,0)
                user.PostMessageW(view,257,key,0)
                time.sleep(.25)
                wait(lambda:min(capture(view))>400)
        change(details,1)
        assert send(view,0x1002,0,None)==original
        change(large,0)
        wait(lambda:min(capture(view))>400)
        print('PASS',name,'all three image pixels and repeat toggle',flush=True)
    finally:
        if main and user.IsWindowEnabled(main): user.PostMessageW(main,16,0,0)
        try: proc.wait(3)
        except subprocess.TimeoutExpired: proc.kill();proc.wait()
        print('exit',proc.returncode)
    assert proc.returncode==0

if len(sys.argv)>1:
    # Disposable build intercepts the external handoff and probes list infotips.
    isolation.preview_engine(sys.argv[1])
    shutil.copy2(sys.argv[1],APP/'NSFW-Zip.exe')
    exercise('double-click.zip',['-p','-mem=AES256'])
    for lang in ('zh-cn','en'):check_tips(lang)
    sys.exit(0)

def adjacent():
    global proc
    folder=OUT/'neighbours'
    folder.mkdir()
    paths=[folder/f'作品 {n}.zip' for n in (1,2,10)]
    for i,path in enumerate(paths):
        with zipfile.ZipFile(path,'w') as z:
            z.write(OUT/f'{i}.bmp','image.bmp')
    (folder/'作品 3.txt').write_text('skip')
    (folder/'作品 4.zip').mkdir()
    raw=paths[-1].read_bytes()
    for i,part in enumerate((raw[:128],raw[128:]),1):
        (folder/f'作品 6.zip.00{i}').write_bytes(part)
    with profile_key() as k:
        winreg.SetValueEx(k,'ThumbnailSize',0,4,128)
    proc=subprocess.Popen([APP/'NSFW-Zip.exe',paths[0]],cwd=OUT)
    main=None
    try:
        main=wait(lambda:next((w for w in windows(proc.pid) if str(paths[0]) in label(w)),None))
        time.sleep(.2)
        large=ctl(main,6383)
        view=ctl(user.GetParent(large),'SysListView32')
        send(ctl(main,6382),245,0,None)
        def go(command,target):
            user.PostMessageW(main,273,command,0)
            wait(lambda:target in label(main))
            time.sleep(.11)
        go(741,paths[0].name)
        go(742,paths[1].name)
        assert user.GetWindowLongW(view,-16)&3==1
        paths[0].rename(folder/'released').rename(paths[0])
        send(large,245,0,None)
        def image(index):
            assert user.GetWindowLongW(view,-16)&3==0
            wait(lambda:capture(view)[index]>600)
            values=capture(view)
            assert max(v for i,v in enumerate(values) if i!=index)<80,values
            return send(view,0x1033,0,None) # LVM_GETITEMSPACING
        spacing=image(1)
        go(742,'作品 6.zip.001')
        assert image(2)==spacing
        go(742,paths[2].name)
        for i in (1,2):
            v=folder/f'作品 6.zip.00{i}'
            v.rename(folder/'released').rename(v)
        go(742,paths[2].name)
        assert image(2)==spacing
        for cmd in [741,741,741,742,741]:
            user.PostMessageW(main,273,cmd,0)
        wait(lambda:paths[0].name in label(main))
        time.sleep(.35)
        assert image(0)==spacing
        paths[1].rename(folder/'released').rename(paths[1])
        print('PASS adjacent order, boundaries, split, rapid switching, old handles and image pixels',flush=True)

        # Switch directly into a longer, reverse-ordered list. The two halves
        # use different pixels to catch stale callbacks and incorrect layout.
        pages=folder/'作品 0.zip'
        with zipfile.ZipFile(pages,'w',zipfile.ZIP_DEFLATED) as z:
            for i in reversed(range(650)):
                z.write(OUT/('1.bmp' if i<325 else '2.bmp'),f'{i:04}.bmp')
        user.MoveWindow(main,0,0,1000,700,True)
        for command in (713,710):send(main,273,command,None)
        go(741,pages.name)
        count=send(view,0x1004,0,None)
        assert count in (650,651)
        def page(key,index,marker):
            user.PostMessageW(view,256,key,0)
            user.PostMessageW(view,257,key,0)
            wait(lambda:send(view,0x100c,-1,1)==index)
            assert image(marker)==spacing
        page(36,0,1)
        page(35,count-1,2)
        # Opening a candidate must leave the last page intact until success.
        locked=folder/'作品 0.7z'
        subprocess.run([APP/'7z.exe','a','-p','-mhe=on',locked,'0.bmp'],cwd=OUT,check=True,
                       input=((secret+'\n')*2).encode(),stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL,timeout=20)
        title=label(main)
        prompt(lambda:user.PostMessageW(main,273,741,0),None)
        assert label(main)==title and send(view,0x100c,-1,1)==count-1
        assert image(2)==spacing
        locked.rename(folder/'locked.bin')
        locked.write_bytes(b'broken')
        user.PostMessageW(main,273,741,0)
        error=wait(lambda:next((w for w in windows(proc.pid) if w!=main and get(w,65535)),None))
        user.PostMessageW(error,16,0,0)
        wait(lambda:user.IsWindowEnabled(main))
        assert label(main)==title and send(view,0x100c,-1,1)==count-1
        assert image(2)==spacing
        print('PASS cancelled password and corrupt neighbour preserve the last thumbnail page',flush=True)
        send(main,273,600,None)
        for command in (703,700):
            send(main,273,command,None)
            assert send(view,0x1032,0,None)==650
            assert send(view,0x100c,-1,1)==count-1
        send(main,273,601,None)
        page(36,0,1)
        go(742,paths[0].name)
        assert image(0)==spacing
        pages.rename(folder/'released').rename(pages)
        print('PASS adjacent sorted pages, focus, selection, details toggle and return',flush=True)
    finally:
        if main:user.PostMessageW(main,16,0,0)
        try:proc.wait(3)
        finally:
            if proc.poll() is None:proc.kill();proc.wait()
        assert proc.returncode==0

adjacent()
with profile_key() as k:
    winreg.SetValueEx(k,'ThumbnailSize',0,4,64)

for case, args in [('plain.zip',[]),('pages.zip',[]),('orientation.zip',[]),('secure.zip',['-p','-mem=AES256']),
                   ('classic.zip',['-p','-mem=ZipCrypto']),('solid.7z',['-p','-ms=on']),
                   ('headers.7z',['-p','-mhe=on'])]:
    exercise(case,args)
