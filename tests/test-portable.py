"""Validate a fresh portable ZIP under an isolated release workspace."""
import runpy
import os
from pathlib import Path
import shutil
import secrets
import sys
import zipfile

import isolation
lab=isolation.release_lab()
root=isolation.ROOT
target=lab/('portable-'+secrets.token_hex(4))
os.environ["NSFW_TEST_PORTABLE"]="1"
os.environ["NSFW_APP"]=str(target)
with zipfile.ZipFile(next((lab/'out').glob('*Portable.zip'))) as z:
    for name in ('NSFW-Zip.exe','NSFW-ZipG.exe'):
        if 'Settings.dat'.encode('utf-16le') not in z.read(name):
            raise RuntimeError("Expected a portable payload")
    assert all('config' not in n.lower() and 'password' not in n.lower() and 'uninstall' not in n.lower() for n in z.namelist())
    z.extractall(target)
globals().update({k:v for k,v in runpy.run_path(str(Path(__file__).with_name('test-batch.py')), run_name='release_test').items() if not k.startswith('__')})
assert APP.parent==OUT and APP!=target
# Run the copy made by the isolated harness, with its own fresh profile.
target=APP
for opened in (fm,ex,key): opened.Close()
winreg.CloseKey(test_hive.value)
cfg=target/'Config'
vault=cfg/'Passwords.dat'
archive=OUT/'plain.zip'
writezip(archive,[('old/001.txt','ok')])
actual_profile=isolation.stamps
before=actual_profile()
subprocess.run([target/"NSFW-Zip.exe","--rename",archive],timeout=8,check=True)
assert (OUT/'plain/001.txt').read_text()=='ok' and archive.exists()
assert (cfg/'Settings.dat').is_file() and not vault.exists()

def bounds(v,item):
    r=(c.c_long*4)()
    assert user.GetWindowRect(get(v,item),c.byref(r))
    return tuple(r)

p,main,sheet=open_page(4)
try:
    v=page(sheet,6362)
    # Match native checkbox pitch and margins, allowing for DPI rounding.
    a,b,x,y=(bounds(v,i) for i in (2501,2502,2510,6360))
    assert abs((b[1]-a[1])-(y[1]-x[1]))<=1
    assert a[::2]==x[::2]==y[::2]==bounds(v,6362)[::2]
    for tab,control in [(3,543),(6,6309),(7,6317)]:
        assert send(sheet,0x400+101,tab,None)
        pane=page(sheet,control)
        assert bounds(pane,control)[:3]==a[:3]
        if tab==3:
            edit_top=bounds(pane,100)[1]
        if tab==6:
            assert bounds(pane,6306)[1]==edit_top
    assert send(sheet,0x400+101,4,None)
    print("PASS options page margins and control spacing",flush=True)
    box=get(v,6362)
    assert send(box,0x147,0,None)==0
    send(box,0x14e,1,None)
    send(v,273,6362+65536,box)
    assert send(sheet,0x400+101,1,None)
    time.sleep(.1)
    v=page(sheet,6353)
    icons=get(v,2304)
    if not send(icons,0xf0,0,None):
        send(icons,0xf5,0,None)
    assert send(icons,0xf0,0,None)==1
    send(v,273,6354,get(v,6354))
finally:finish(p,main,sheet,True)
p,main,sheet=open_page(4)
try:
    assert send(get(page(sheet,6362),6362),0x147,0,None)==1
finally:finish(p,main,sheet,False)
probe=lab/'shell-portable.exe'
assert probe.exists()
result=subprocess.run([probe,target/'NSFW-ZipShell.dll',archive,'--check-logo'],check=True,stdout=subprocess.PIPE,timeout=6)
assert 'NSFWZip.Extract.15' in result.stdout.decode('utf8')
assert actual_profile()==before
print("PASS separate settings, Shell menu icons on both levels and persistence",flush=True)

def close(p):
    for w in windows(p.pid):user.PostMessageW(w,16,0,0)
    try:p.wait(2)
    finally:
        if p.poll() is None:p.kill();p.wait()
p=subprocess.Popen([target/'NSFW-Zip.exe',archive])
try:
    w=wait_for(p.pid,lambda w:str(archive) in label(w))
    click(w,903)
    v=wait_for(p.pid,lambda h:get(h,109) and get(h,108))
    put(get(v,102),'release')
    put(get(v,103),password)
    send(v,273,105,None)
    assert send(get(v,101),0x1004,0,None)==1
    click(v)
    wait_for(p.pid,lambda h:h==w and user.IsWindowEnabled(h))
finally:close(p)
raw=vault.read_bytes()
assert all(password.encode(enc) not in raw for enc in ['utf-8','utf-16-le'])
assert actual_profile()==before
moved=lab/('迁移验证 '+secrets.token_hex(4))
shutil.copytree(target,moved)
p=subprocess.Popen([moved/'NSFW-Zip.exe',archive])
try:
    w=wait_for(p.pid,lambda w:str(archive) in label(w))
    click(w,903)
    v=wait_for(p.pid,lambda h:get(h,109) and get(h,108))
    assert send(get(v,101),0x1004,0,None)==1
    click(v,2)
    time.sleep(.1)
finally:close(p)
print("PASS same-account move, archived-file browser and protected vault",flush=True)

bad=moved/'Config/Passwords.dat'
bad.write_bytes(b'invalid synthetic portable vault')
p=subprocess.Popen([moved/'NSFW-Zip.exe',archive])
try:
    w=wait_for(p.pid,lambda w:str(archive) in label(w))
    click(w,903)
    alert=wait_for(p.pid,lambda h:h!=w and label(h)=='NSFW-Zip' and get(h,20))
    assert any(x in label(get(alert,65535)) for x in ['保留','unchanged'])
    user.PostMessageW(alert,16,0,0)
    time.sleep(.2)
finally:close(p)
assert bad.read_bytes()==b'invalid synthetic portable vault' and vault.read_bytes()==raw
print("PASS unreadable vault retained",flush=True)
blocked=lab/('blocked-'+secrets.token_hex(4))
shutil.copytree(target,blocked,ignore=shutil.ignore_patterns('Config'))
(blocked/'Config').write_bytes(b'not a directory')
for exe in ["NSFW-Zip.exe","NSFW-ZipG.exe"]:
    p=subprocess.Popen([blocked/exe,archive])
    try:
        alert=wait_for(p.pid,lambda h:'Portable' in label(h))
        assert 'Config' in label(get(alert,65535))
        user.PostMessageW(alert,16,0,0)
        assert p.wait(3)!=0
    finally:close(p)
settings=moved/'Config/Settings.dat'
settings.chmod(0o444)
p=subprocess.Popen([moved/'NSFW-Zip.exe',archive])
try:
    alert=wait_for(p.pid,lambda h:'Portable' in label(h))
    assert 'Config' in label(get(alert,65535))
    user.PostMessageW(alert,16,0,0)
    assert p.wait(3)!=0
finally:
    close(p)
    settings.chmod(0o666)
assert actual_profile()==before
print("PASS inaccessible Config fails without registry fallback",flush=True)
for app in [target,lab/'desktop',ROOT/'dist/7zip-26.06-x64']:
    demo=OUT/('cli-'+app.name)
    demo.mkdir()
    original=demo/'file.txt'
    def cli(*args):
        subprocess.run([app/'7z.exe',*args],cwd=demo,check=True,stdout=subprocess.DEVNULL,timeout=10)
    original.write_bytes(b'one')
    cli('a','demo.7z',original.name)
    original.write_bytes(b'changed data')
    cli('u','demo.7z',original.name)
    cli('t','demo.7z')
    cli('x','demo.7z','-oout')
    assert (demo/'out/file.txt').read_bytes()==original.read_bytes()
    original.write_bytes(os.urandom(64000))
    cli('a','-v24k','vol.7z',original.name)
    cli('x','vol.7z.001','-osplit')
    assert (demo/'split/file.txt').read_bytes()==original.read_bytes()
    print("PASS compress, update, test, extract and volumes",app.name,flush=True)
