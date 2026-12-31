"""Exercise search in the actual portable panel, on a private desktop."""
import runpy
import sys
import warnings
import winreg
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

def window_class(h):
    name=c.create_unicode_buffer(80)
    u.GetClassNameW(h,name,80)
    return name.value

def search_status(p,main):
    for h in handles(p.pid,main):
        if window_class(h)=='msctls_statusbar32':return h
    raise AssertionError('Panel status bar missing')

def press(hwnd,vk,ctrl=False,shift=False):
    u.SetFocus(hwnd)
    assert u.GetFocus()==hwnd
    state=(c.c_ubyte*256)()
    state[17]=state[162]=128*ctrl
    state[16]=state[160]=128*shift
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
        query('*.DAT；*.bmp',3)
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

# The two files have the same path and size. Only their bytes distinguish them.
duplicates=work/'duplicates.zip'
with warnings.catch_warnings(),zipfile.ZipFile(duplicates,'w') as z:
    warnings.filterwarnings('ignore',message='Duplicate name:')
    z.writestr('nested/dupe.txt',b'alpha')
    z.writestr('nested/dupe.txt',b'bravo')
    z.writestr('nested/z.txt',b'not selected')

def focus_and_selection():
    return send(view,0x100c,-1,1),[i for i in range(count()) if send(view,0x102c,i,2)]

def pick_duplicate(n):
    press(view,36)
    for _ in range(count()-3+n):press(view,40)
    index=count()-3+n
    assert focus_and_selection()==(index,[index]),focus_and_selection()

with Process(managers[1],duplicates) as p:
    main,view=p.wait_for(lambda:list_ready(p,1),6)
    panel=u.GetParent(view)
    assert u.AttachThreadInput(k.GetCurrentThreadId(),p.tid,1)
    try:
        u.SetActiveWindow(main)
        send(main,273,703,None)
        send(main,273,743,None)
        query('dupe.txt',2)
        select_first()
        send(get(panel,6443),245,0,None)
        assert 'nested' in label(main) and count() in (3,4)
        assert focus_and_selection()==(count()-3,[count()-3]),focus_and_selection()
        assert extract('located')=={'dupe.txt':b'alpha'}
        for n,data in enumerate((b'alpha',b'bravo')):
            pick_duplicate(n)
            before=focus_and_selection()
            press(view,ord('F'),True)
            query('z.txt',1)
            if n:send(get(panel,6444),245,0,None)
            else:press(get(panel,6440),27)
            assert before==focus_and_selection(),(before,focus_and_selection())
            assert extract('duplicate-'+str(n))=={'dupe.txt':data}
        print('PASS duplicate path, locate, Escape, Close and extracted bytes',flush=True)
        pick_duplicate(0)
        press(view,40,True)
        before=focus_and_selection()
        assert before==(count()-2,[count()-3]),before
        send(main,273,743,None)
        query('missing',0)
        press(get(panel,6440),27)
        assert before==focus_and_selection(),(before,focus_and_selection())
        press(view,32,True)
        before=focus_and_selection()
        assert before==(count()-2,[count()-3,count()-2]),before
        send(main,273,743,None)
        query('missing',0)
        send(get(panel,6444),245,0,None)
        assert before==focus_and_selection(),(before,focus_and_selection())
        print('PASS independent focus and multi-selection on duplicate paths',flush=True)
        send(main,273,735,None)  # Parent folder
        send(main,273,731,None)  # Flat view includes the implicit nested folder
        assert count() in (4,5)
        pick_duplicate(1)
        before=focus_and_selection()
        send(main,273,743,None)
        query('z.txt',1)
        press(get(panel,6440),27)
        assert before==focus_and_selection(),(before,focus_and_selection())
        assert extract('flat-duplicate')=={'dupe.txt':b'bravo'}
        send(main,273,743,None)
        query('dupe.txt',2)
        select_first()
        send(get(panel,6443),245,0,None)
        assert 'nested' in label(main) and focus_and_selection()==(count()-3,[count()-3])
        assert extract('flat-locate')=={'dupe.txt':b'alpha'}
        print('PASS duplicate selection and locate from flat view',flush=True)
        # Sorting by size can reverse equal-name ties. Compare the bytes of
        # the chosen result before and after locating it, independent of row order.
        pick_duplicate(0)
        send(main,273,743,None)
        query('dupe.txt',2)
        send(main,273,713,None)
        press(get(panel,6440),27)
        assert send(view,0x1032,0,None)==1
        assert extract('sorted-close')=={'dupe.txt':b'alpha'}
        seen=set()
        for n,vk in enumerate((36,35)):
            send(main,273,743,None)
            query('dupe.txt',2)
            press(view,vk)
            expected=extract('sorted-result-'+str(n))
            press(view,vk)
            send(get(panel,6443),245,0,None)
            assert send(view,0x1032,0,None)==1
            assert extract('sorted-locate-'+str(n))==expected
            seen.add(expected['dupe.txt'])
        assert seen=={b'alpha',b'bravo'}
        print('PASS sorted duplicate paths, close and locate by content',flush=True)
    finally:
        u.AttachThreadInput(k.GetCurrentThreadId(),p.tid,0)
    close_manager(p,main,1)
assert exclusive(duplicates)

positions=work/'positions.zip'
with zipfile.ZipFile(positions,'w') as z:
    for i in range(480):z.writestr(f'{i:03}.txt',b'x'*(i+1))

def page(mode):
    # Report and list views expose the first row or column via GetTopIndex.
    # Icon views use pixel scroll positions. GetTopIndex always returns zero.
    return (send(view,0x1027,0,None),u.GetScrollPos(view,0 if mode==2 else 1))

def on_screen(row):
    return bool(send(view,0x10b6,row,None))  # LVM_ISITEMVISIBLE

def search_one():
    send(main,273,743,None)
    query('023.txt',1)

with Process(managers[1],positions) as p:
    main,view=p.wait_for(lambda:list_ready(p,480),6)
    panel=u.GetParent(view)
    assert u.AttachThreadInput(k.GetCurrentThreadId(),p.tid,1)
    try:
        u.SetActiveWindow(main)
        u.MoveWindow(main,0,0,860,540,True)
        for mode in (3,0,1,2):
            send(main,273,700+mode,None)
            press(view,36)
            press(view,40)
            # Scroll without moving focus, then hide the page with a filter.
            send(view,0x1013,310,None)
            before=page(mode),focus_and_selection()
            assert not on_screen(before[1][0]) and on_screen(310),before
            search_one()
            send(get(panel,6444),245,0,None)
            after=page(mode),focus_and_selection()
            assert before==after and on_screen(310),(mode,before,after)
        print('PASS all four views, offscreen focus and unchanged scroll position',flush=True)

        # Column width can change when the search adds a path column.
        press(view,36)
        press(view,34)
        before=page(2),focus_and_selection()
        search_one()
        press(get(panel,6440),27)
        assert (page(2),focus_and_selection())==before
        print('PASS list column alignment with visible focus',flush=True)

        for src,dst in ((3,0),(0,1),(1,2),(2,3)):
            send(main,273,700+src,None)
            press(view,36)
            send(view,0x1013,310,None)
            before=focus_and_selection()
            anchor=page(src)[0] if src>=2 else next(i for i in range(count()) if on_screen(i))
            search_one()
            send(main,273,700+dst,None)
            send(get(panel,6444),245,0,None)
            assert on_screen(anchor) and before==focus_and_selection(),(src,dst,anchor,page(dst))
        print('PASS view changes keep the original page in view',flush=True)

        send(main,273,700,None)
        press(view,36)
        send(view,0x1013,310,None)
        anchor=next(i for i in range(count()) if on_screen(i))
        before=focus_and_selection()
        search_one()
        send(view,0x20a,(120<<16)|8,None)
        isolation.verify()
        press(get(panel,6440),27)
        assert on_screen(anchor) and before==focus_and_selection(),(anchor,page(0))
        print('PASS thumbnail zoom during search',flush=True)

        send(main,273,703,None)
        press(view,36)
        for _ in range(4):press(view,34)
        row,items=focus_and_selection()
        assert items==[row] and on_screen(row)
        offset=row-page(3)[0]
        search_one()
        send(main,273,713,None)
        press(get(panel,6440),27)
        new,items=focus_and_selection()
        assert new!=row and items==[new] and on_screen(new)
        assert new-page(3)[0]==offset,(new,row,offset,page(3))
        assert new+row==479+2*(count()-480)  # Reverse order, ignoring the optional parent row.
        print('PASS reordered focus, selection and vertical position',flush=True)
    finally:
        u.AttachThreadInput(k.GetCurrentThreadId(),p.tid,0)
    close_manager(p,main,1)
assert exclusive(positions)

# Keep a small root so that closing search is independent of the result count.
large=work/'typing.zip'
with zipfile.ZipFile(large,'w') as z:
    for i in range(30000):z.writestr(f'文件夹/测试图像{i:05}.jpg',b'')
    z.writestr('文件夹/测试文本.txt',b'commit')

def enter_text(text):
    assert send(edit,12,0,c.c_wchar_p(text))

# Earlier cases intentionally leave flat mode enabled in their own copy.
typing_app=isolation.copy_portable(work/'typing-app')
with Process(typing_app/'NSFW-Zip.exe',large) as p:
    main,view=p.wait_for(lambda:list_ready(p,1),6)
    panel=u.GetParent(view)
    assert u.AttachThreadInput(k.GetCurrentThreadId(),p.tid,1)
    try:
        u.SetActiveWindow(main)
        send(main,273,703,None)
        root_count=count()
        send(main,273,743,None)
        edit=get(panel,6440)
        enter_text('测试图')
        p.wait_for(lambda:count()==30000,8)
        bar=search_status(p,main)
        assert label(bar) in ('匹配 30000 项','30000 matches')
        press(view,35)
        assert send(view,0x100c,-1,2)==29999
        u.SetFocus(edit)
        enter_text('测试图像')
        time.sleep(.55)
        press(edit,13)
        assert u.GetFocus()==view and send(view,0x100c,-1,2)==29999
        assert label(bar) in ('匹配 30000 项，已选 1 项','30000 matches, 1 selected')
        print('PASS unchanged large result retains selection across typing and Enter',flush=True)

        u.SetFocus(edit)
        query('未命中',0)
        # Simulate IME messages without changing the machine's input method.
        send(edit,0x010d,0,None)
        enter_text('测试图')
        time.sleep(.55)
        assert count()==0
        for vk in (13,27,9):
            press(edit,vk)
            assert get(panel,6440)==edit and u.GetFocus()==edit and count()==0
        enter_text('测试文本')
        send(edit,0x010e,0,None)
        p.wait_for(lambda:count()==1,4)
        print('PASS IME composition defers filtering until commit',flush=True)

        for text in ('测','测试','测试图像','测试图','测试',''):
            enter_text(text)
            time.sleep(.04)
        enter_text('测试图像00000')
        press(edit,13)
        time.sleep(.4)
        assert count()==1
        select_first()
        assert extract('latest')=={'测试图像00000.jpg':b''}
        print('PASS rapid edits and immediate Enter replace an equal-size result',flush=True)

        u.SetFocus(edit)
        enter_text('测试图像')
        time.sleep(.19)
        enter_text('不存在')
        p.wait_for(lambda:count()==0,5)
        time.sleep(.4)
        assert count()==0
        enter_text('测试图像')
        time.sleep(.19)
        press(edit,27)
        time.sleep(.4)
        assert not get(panel,6440) and count()==root_count
        print('PASS superseded large result and Escape cancel pending updates',flush=True)
    finally:
        u.AttachThreadInput(k.GetCurrentThreadId(),p.tid,0)
    close_manager(p,main,1)
assert exclusive(large)

# Use a fresh portable hive per language. Only the synthetic list body is
# compared, since the common control can cache empty text across searches.
def list_body(view):
    gdi=c.windll.gdi32
    r=w.RECT()
    assert u.GetClientRect(view,c.byref(r))
    x,y=r.right,r.bottom
    dc=u.GetDC(view)
    mem=gdi.CreateCompatibleDC(dc)
    bitmap=gdi.CreateCompatibleBitmap(dc,x,y)
    old=gdi.SelectObject(mem,bitmap)
    try:
        assert u.PrintWindow(view,mem,3)
        gdi.SelectObject(mem,old)
        buf=c.create_string_buffer(x*y*4)
        info=struct.pack('<IiiHHIIiiII',40,x,y,1,32,0,len(buf),0,0,0,0)
        assert gdi.GetDIBits(mem,bitmap,0,y,buf,info,0)
        return hashlib.sha256(buf.raw[4*x*(y//4):4*x*(3*y//4)]).digest()
    finally:
        gdi.SelectObject(mem,old)
        gdi.DeleteObject(bitmap)
        gdi.DeleteDC(mem)
        u.ReleaseDC(view,dc)

def check_search_keys(main,panel,view,lang):
    press(view,ord('F'),ctrl=True)
    edit,box,scope,locate,close=[get(panel,i) for i in range(6440,6445)]
    assert edit and u.GetFocus()==edit
    assert send(edit,12,0,c.c_wchar_p('bmp'))
    stops=[edit,box,scope,locate,close,view,edit]
    for reverse in (False,True):
        order=stops[::-1] if reverse else stops
        for here,target in zip(order,order[1:]):
            assert u.GetFocus()==here
            press(here,9,shift=reverse)
            assert u.GetFocus()==target and count()==2,(here,target,u.GetFocus())
    assert label(edit)=='bmp'
    press(edit,9)
    for vk in (27,13,9):
        send(box,0x14f,1,None)  # CB_SHOWDROPDOWN
        assert send(box,0x157,0,None)
        press(box,vk)
        assert get(panel,6440)==edit and not send(box,0x157,0,None)
        assert u.GetFocus()==(scope if vk==9 else box)
    press(scope,32)
    assert not send(scope,0xf0,0,None) and count()==1
    for h in (scope,box,edit):
        press(h,13)
        assert u.GetFocus()==view and count()==1 and get(panel,6440)==edit
    press(view,ord('F'),ctrl=True)
    assert u.GetFocus()==edit
    assert send(edit,12,0,c.c_wchar_p('missing'))
    press(edit,9)
    assert u.GetFocus()==box and count()==0 and not u.IsWindowEnabled(locate)
    press(box,9)
    press(scope,9)
    assert u.GetFocus()==close
    press(close,9,shift=True)
    assert u.GetFocus()==scope
    press(close,13)
    assert not get(panel,6440) and u.GetFocus()==view
    print('PASS search Tab order, disabled button, drop-down, Space and Enter',lang,flush=True)

    send(main,273,743,None)
    query('Target',1)
    press(get(panel,6443),13)
    assert not get(panel,6440) and '深层' in label(main) and u.GetFocus()==view
    assert send(view,0x1032,0,None)==1
    send(main,273,735,None)
    send(main,273,735,None)
    assert count() in (93,94)
    for control in (6440,6441,6442,6443,6444,None):
        send(main,273,743,None)
        press(get(panel,control) if control else view,27)
        assert not get(panel,6440) and u.GetFocus()==view
    print('PASS keyboard locate and Escape from every search control',lang,flush=True)

def check_search_layout(p,main,panel,view,lang):
    send(main,273,743,None)
    def rect(h):
        r=w.RECT()
        assert u.GetWindowRect(h,c.byref(r))
        return r.left,r.top,r.right,r.bottom

    controls=[get(panel,i) for i in range(6440,6445)]
    edit,box,recursive,locate,close=controls
    dpi=u.GetDpiForWindow(panel)
    query('*.bmp',2)
    choose(1,2)
    send(recursive,245,0,None)
    assert count()==1
    select_first()
    initial=focus_and_selection()
    for dual in (False,True):
        if dual:
            send(main,273,732,None)
            assert len([h for h in handles(p.pid,main) if window_class(h)=='SysListView32'])==2
        for width in (1024,680,480,360,260,180,0,360,680,1024):
            # A fixed 270 px frame also exercises the splitter's 120 px minimum.
            frame=round(width*dpi/96) if width else 270
            assert u.MoveWindow(main,0,0,frame,round(780*dpi/96),True)
            left,top,right,_=rect(panel)
            boxes=[rect(h) for h in controls]
            for i,(x,y,r,b) in enumerate(boxes):
                assert left<=x<r<=right and top<=y<b<=rect(view)[1],(lang,width,dual,boxes)
                for a,t,z,d in boxes[:i]:
                    assert r<=a or x>=z or b<=t or y>=d,(lang,width,dual,boxes)
            # Wide panels use a single row. In a narrow pane the input
            # gets the full row, and labels keep their natural width.
            if width==1024 and not dual:
                assert max(v[1] for v in boxes)<min(v[3] for v in boxes)
                natural=[z-x for x,t,z,d in boxes]
                titles=[label(h) for h in controls]
            if right-left<=round(280*dpi/96):
                assert boxes[0][2]-boxes[0][0]>=right-left-2*round(6*dpi/96)
                assert boxes[0][3]<=boxes[1][1]
            # The tightest widths can shed padding but must not shrink
            # captions in proportion to the panel.
            padding=4*round(3*dpi/96)
            for i in range(1,5):
                if label(controls[i])==titles[i]:
                    assert boxes[i][2]-boxes[i][0]>=natural[i]-padding,(lang,width,i,boxes)
            assert label(edit)=='*.bmp' and send(box,0x147,0,None)==1
            assert not send(recursive,0xf0,0,None) and u.IsWindowEnabled(locate)
            assert count()==1 and focus_and_selection()==initial
        assert [label(h) for h in controls]==titles
    send(main,273,732,None)
    send(close,245,0,None)
    assert not get(panel,6440)
    print('PASS search layout, resizing and dual panes',lang,dpi,flush=True)

for lang in ('zh-cn','en'):
    profile=isolation.copy_portable(work/('feedback-'+lang))
    hive=isolation.open_hive(profile/'Config/Settings.dat')
    try:
        with winreg.CreateKey(hive.value,r'Software\NSFW-Zip') as key_handle:
            winreg.SetValueEx(key_handle,'Lang',0,winreg.REG_SZ,lang)
    finally:
        winreg.CloseKey(hive.value)
    isolation.verify()
    with Process(profile/'NSFW-Zip.exe',archive) as p:
        main,view=p.wait_for(lambda:list_ready(p,93),6)
        panel=u.GetParent(view)
        bar=search_status(p,main)
        def expect(zh,en):
            expected=zh if lang=='zh-cn' else en
            assert label(bar)==expected,(lang,label(bar),expected)
        assert u.AttachThreadInput(k.GetCurrentThreadId(),p.tid,1)
        try:
            u.SetActiveWindow(main)
            check_search_layout(p,main,panel,view,lang)
            u.MoveWindow(main,0,0,860,540,True)
            send(main,273,703,None)
            check_search_keys(main,panel,view,lang)
            send(main,273,743,None)
            edit=get(panel,6440)
            expect('匹配 97 项','97 matches')
            enter_text('bmp')
            expect('正在搜索…','Searching…')
            p.wait_for(lambda:count()==2,4)
            expect('匹配 2 项','2 matches')
            select_first()
            expect('匹配 2 项，已选 1 项','2 matches, 1 selected')
            query('*.bmp',2)
            expect('匹配 2 项，已选 1 项','2 matches, 1 selected')
            send(get(panel,6442),245,0,None)
            expect('匹配 1 项','1 match')
            choose(2,0)
            expect('未找到匹配项','No matches found')
            choose(0,1)
            u.SetFocus(edit)
            send(edit,0x010d,0,None)
            enter_text('missing')
            expect('正在输入…','Composing…')
            send(edit,0x010e,0,None)
            p.wait_for(lambda:count()==0,4)
            expect('未找到匹配项','No matches found')
            missing=list_body(view)
            enter_text('also-missing')
            expect('正在搜索…','Searching…')
            time.sleep(.35)
            expect('未找到匹配项','No matches found')
            assert list_body(view)==missing
            query('empty',1)
            select_first()
            press(view,13)
            assert not get(panel,6440) and 'empty' in label(main)
            original=label(bar)
            send(main,273,743,None)
            query('missing',0)
            expect('此文件夹为空','This folder is empty')
            assert list_body(view)!=missing
            press(get(panel,6440),27)
            assert not get(panel,6440) and label(bar)==original
            print('PASS search counts, selection, progress, no matches and empty folder',lang,flush=True)
        finally:
            u.AttachThreadInput(k.GetCurrentThreadId(),p.tid,0)
        close_manager(p,main,1)
assert exclusive(archive)
