"""Read only synthetic task status cells and their details on Windows x64."""
import runpy
import uuid
from pathlib import Path

globals().update({k:v for k,v in runpy.run_path(str(Path(__file__).with_name('test-batch.py'))).items()
                  if not k.startswith('__')})
isolation.require(vault==APP/'Config'/'Passwords.dat' and not vault.exists(),'Fresh test vault required')

# The owner-data list exposes subitems via IAccessible::get_accDescription.
# A child VARIANT on Windows x64 has type VT_I4 and a one-based row number.
class ChildId(c.Structure):
    _fields_=[('vt',c.c_longlong),('id',c.c_longlong),('reserved',c.c_longlong)]

def status_cell(view,row):
    iid=c.create_string_buffer(uuid.UUID('618736e0-3c3d-11cf-810c-00aa00389b71').bytes_le)
    ptr=c.c_void_p()
    ole=c.windll.ole32
    hr=ole.CoInitialize(None)
    try:
        assert c.windll.oleacc.AccessibleObjectFromWindow(view,-4,iid,c.byref(ptr))==0
        table=c.cast(ptr,c.POINTER(c.POINTER(c.c_void_p)))[0]
        description=c.WINFUNCTYPE(c.c_long,c.c_void_p,ChildId,c.POINTER(c.c_void_p))(table[12])
        value=c.c_void_p()
        try:
            assert description(ptr,ChildId(3,row+1,0),c.byref(value))==0 and value
            return c.wstring_at(value)
        finally:
            if value:c.windll.oleaut32.SysFreeString(value)
            c.WINFUNCTYPE(c.c_ulong,c.c_void_p)(table[2])(ptr)
    finally:
        if hr>=0:ole.CoUninitialize()

def details(p,view,index):
    pos=row_point(view,index)
    for msg in (513,514,515,514):
        user.PostMessageW(view,msg,1 if msg!=514 else 0,pos)
    dlg=wait_for(p.pid,lambda h:label(h) in ('任务详情','Task details'))
    time.sleep(.12)
    text=label(get(dlg,65535))
    user.PostMessageW(dlg,16,0,0)
    wait_for(p.pid,lambda h:h==user.GetParent(view) and user.IsWindowEnabled(h))
    return text

def exercise(en):
    lang='en' if en else 'zh-cn'
    winreg.SetValueEx(key,'Lang',0,winreg.REG_SZ,lang)
    isolation.verify()
    d=fixture(lang)
    files=[d/(s+'.zip') for s in 'ABCD']
    writezip(files[0],[(f'{i:05d}.txt',b'item') for i in range(2500)])
    files[1].write_bytes(b'broken')
    make('case','third.txt',pw=password.encode()).rename(files[2])
    make('case4','fourth.txt',pw=other.encode()).rename(files[3])
    p=subprocess.Popen([g,'--here',*files],cwd=d)
    marker='Password set' if en else '已指定密码'
    waiting,failed,skipped,done=('Waiting','Failed','Skipped','Done') if en else ('等待','失败','跳过','完成')
    def check(row,state,assigned=False,detail=False):
        view=get(w,6504)
        expected=state+(' · '+marker if assigned else '')
        texts=[status_cell(view,row)]
        if detail:texts.append(details(p,view,row))
        for text in texts:
            assert password not in text and other not in text
            assert expected in text and (marker in text)==assigned,(row,state,assigned)
    try:
        w=wait_for(p.pid,lambda h:get(h,6500))
        send(get(w,6500),245,0,None)
        send(get(w,446),245,0,None)
        wait_for(p.pid,lambda h:h==w and send(get(w,6504),0x1004,0,None)==4)
        check(3,waiting)
        assign_password(p,w,[3],other)
        check(3,waiting,True,True)
        check(2,waiting)
        send(get(w,446),245,0,None)
        pw=wait_for(p.pid,lambda h:get(h,6312) and 'C.zip' in label(get(h,6312)))
        click(pw,6311)
        w=board_ready(p)
        summary=label(get(w,6501))
        check(3,done)
        check(1,failed)
        check(2,skipped)
        send(get(w,6508),245,0,None)
        assign_password(p,w,[0,1],password)
        check(0,failed,True,True)
        check(1,skipped,True,True)
        view=get(w,6504)
        width=send(view,0x101d,1,None)
        send(view,0x101e,1,-1)  # Compare against native column autosizing.
        assert send(view,0x101d,1,None)<=width
        send(view,0x101e,1,width)
        assign_password(p,w,[0],'',True)
        check(0,failed,True)
        assign_password(p,w,[1],'')
        check(1,skipped,False,True)
        assert label(get(w,6501))==summary
        send(get(w,6508),245,0,None)
        check(0,done)
        check(1,failed,True)
        check(2,skipped)
        # Retry only B. C keeps its own assignment until rejected by the engine.
        assign_password(p,w,[2],other)
        make('fixed','second.txt',pw=password.encode()).replace(files[1])
        select_row(view,1)
        click(w,6515)
        w=board_ready(p,w)
        assert (d/'second.txt').read_bytes()==b'payload'
        check(1,done)
        check(2,skipped,True)
        click(w,6505)
        wrong=wait_for(p.pid,lambda h:get(h,6312) and 'C.zip' in label(get(h,6312)))
        assert len(label(get(wrong,6312)).splitlines())>=2
        click(wrong,6311)
        w=board_ready(p,w)
        check(2,skipped)
        user.PostMessageW(w,16,0,0)
        p.wait(5)
        assert not vault.exists()
        print('PASS',lang,'status, details, width, filter, cancel, clear, selective retry and rejection',flush=True)
    finally:
        if p.poll() is None:p.kill();p.wait()
        isolation.verify()

if __name__=='__main__':
    try:
        user.SetProcessDPIAware()
        start()
        exercise(False)
        exercise(True)
    finally:
        reset()
        isolation.verify()
