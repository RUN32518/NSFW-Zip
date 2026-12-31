import os, runpy, sys
os.environ['NSFW_TEST_PORTABLE']='1'
from pathlib import Path
globals().update({k:v for k,v in runpy.run_path(str(Path(__file__).with_name('test-credentials.py'))).items() if not k.startswith('__')})
lab=isolation.release_lab()
isolation.require(not (lab/"Installed").exists(), "Expected unused setup workspace")
def controls(w):
    out=[]
    @enum
    def take(h,_):
        if user.IsWindowVisible(h):
            cl=c.create_unicode_buffer(100)
            user.GetClassNameW(h,cl,len(cl))
            out.append((h,user.GetDlgCtrlID(h),cl.value,label(h)))
        return 1
    user.EnumChildWindows(w,take,0)
    return out
def button(h):
    user.PostMessageW(h,245,0,0)
    time.sleep(.2)
setup=next((lab/"out").glob("*-x64.exe"))
folder=lab/"Installed"

import shutil
db=r"Software\NSFWZip-Test-"+lab.name[8:]
userkey=winreg.HKEY_CURRENT_USER
classes="Classes\\"
server=classes+r"CLSID\{B17AAF26-905B-482A-ACAB-A9517E0682D0}\InprocServer32"
prefs="NSFW-Zip"
def read(path,name=""):
    try:
        with winreg.OpenKey(userkey, db+"\\"+path) as k:return winreg.QueryValueEx(k,name)[0]
    except FileNotFoundError:return None
def write(path,value,name=""):
    with winreg.CreateKey(userkey,db+"\\"+path) as k:winreg.SetValueEx(k,name,0,1,value)
def checked(h):
    return bool(send(h,240,0,None))
def await_finish(p,mapped=False,choice=None):
    assert read('', 'RestartConfirmed') is None
    end=time.monotonic()+9
    while p.poll()==None:
        assert time.monotonic()<end,[(label(h),[s for _,_,_,s in controls(h) if s][:12]) for h in windows(p.pid)]
        for w in windows(p.pid):
            if get(w,1) and ("完成" in label(get(w,1)) or "Finish" in label(get(w,1))):
                view=controls(w)
                if mapped:
                    assert any('下次登录' in s or 'sign in again' in s for _,_,_,s in view), view
                restart=[h for h,_,t,s in view if t=='Button' and s in
                         ('重启电脑以应用全部更新','Restart my PC to apply all updates')]
                assert len(restart)==int(choice is not None),view
                if restart:
                    box=restart[0]
                    launch=next(h for h,_,t,s in view if t=='Button' and 'NSFW-Zip' in s)
                    assert not checked(box) and not checked(launch)
                    if choice in ('yes','no'):
                        button(launch)
                        button(box)
                        assert checked(box) and not checked(launch)
                        button(launch)
                        assert not checked(box) and checked(launch)
                        button(box)
                        assert checked(box) and not checked(launch)
                button(get(w,1))
                if choice in ('yes','no'):
                    question=wait_for(p.pid,lambda h:h!=w and get(h,6) and get(h,7))
                    # Only answer the unique, no-reboot lab prompt.
                    if not any('[LAB '+lab.name[8:]+']' in s for _,_,_,s in controls(question)):
                        raise RuntimeError('Unknown confirmation dialog')
                    assert send(question,0x400,0,None)&0xffff==7  # DM_GETDEFID, IDNO
                    button(get(question,6 if choice=='yes' else 7))
                break
        time.sleep(.05)
    assert p.returncode==0,p.returncode
    assert read('', 'RestartConfirmed')==(1 if choice=='yes' else None)
    if choice=='yes':
        with winreg.OpenKey(userkey,db,0,winreg.KEY_SET_VALUE) as k:
            winreg.DeleteValue(k,'RestartConfirmed')
    print("PASS finish page",choice or 'uninstaller',flush=True)
def run_wizard(chinese,shell,upgrade=False,mapped=False,installer=setup):
    p=subprocess.Popen([installer])
    try:
        w=wait_for(p.pid,lambda w:get(w,1002) and get(w,1))
        box=get(w,1002)
        for i in range(send(box,0x146,0,None)):
            send(box,0x14e,i,None)
            if ('English' not in label(box))==chinese:break
        assert ('English' not in label(box))==chinese
        button(get(w,1))
        w=wait_for(p.pid,lambda w:'NSFW-Zip ' in label(w) and get(w,1))
        button(get(w,1))
        assert str(folder) in [s for _,_,t,s in controls(w) if t=='Edit']
        button(get(w,1))
        form={s:h for h,_,t,s in controls(w) if t=='Button' and s}
        kinds={s:h for s,h in form.items() if s.startswith('.')}
        assert len(kinds)==40,list(form)
        selected={s for s,h in kinds.items() if checked(h)}
        assert selected==({'.zip','.rar'} if upgrade else set()),selected
        menu=next(h for s,h in form.items() if 'NSFW-Zip' in s)
        if upgrade:
            assert checked(menu)==shell
            click(w)
            await_finish(p,mapped,choice="no" if chinese else "yes")
            return
        assert checked(menu)
        if not shell:button(menu)
        button(form['全选' if chinese else 'Select all'])
        assert all(checked(h) for h in kinds.values())
        button(form['全不选' if chinese else 'Clear all'])
        assert not any(checked(h) for h in kinds.values())
        button(kinds['.zip'])
        button(kinds['.rar'])
        click(w)
        time.sleep(.4)
        await_finish(p,choice="later")
    finally:
        if p.poll()==None:p.kill();p.wait()

def uninstall(chinese,settings,vault):
    exe=lab/'uninstaller-test.exe'
    shutil.copyfile(folder/'Uninstall.exe',exe)
    p=subprocess.Popen('"'+str(exe)+'" _?='+str(folder))
    try:
        w=wait_for(p.pid,lambda w:get(w,1) and any("密码管理器" in t or "Password Manager" in t for _,_,_,t in controls(w)))
        options=[(s,h) for h,_,t,s in controls(w) if t=='Button' and ('同时删除' in s or 'Also delete' in s)]
        assert len(options)==2 and all(not checked(h) for s,h in options),options
        assert ('同时删除' in options[0][0])==chinese
        if settings:button(options[0][1])
        if vault:button(options[1][1])
        click(w)
        time.sleep(.4)
        if vault:
            question=wait_for(p.pid,lambda h:h!=w and get(h,6))
            button(get(question,6))
        await_finish(p)
    finally:
        if p.poll()==None:p.kill();p.wait()

def suite():
    passwords=lab/'Profile'/'Passwords.dat'
    write(classes+r".zip\OpenWithProgids",'keep','Bandizip.zip')
    write(classes+r"*\shellex\ContextMenuHandlers\7-Zip",'unchanged')
    write(classes+r"*\shellex\ContextMenuHandlers\NSFW-Zip-Portable",'portable')
    for i in range(4):
        settings,vault=bool(i&1),bool(i&2)
        chinese=i%2==0
        write(classes+".zip","7-Zip.zip")
        write(classes+".rar","Bandizip.rar")
        write(r"Machine\Classes\.7z",'NSFW-Zip.7z')
        write(r"Machine\Classes\NSFW-Zip.7z\shell\open\command",'"'+str(folder/'NSFW-Zip.exe')+'" "%1"')
        write(r"Machine\Classes\NSFW-Zip.7z",'Original.7z','PreviousProgID')
        write(r"Machine\Classes\NSFW-Zip.cab\shell\open\command",'foreign path')
        write(prefs,"seed","Preference")
        passwords.parent.mkdir(exist_ok=True)
        passwords.write_bytes(b"synthetic test marker")
        previous=lab/'previous-setup.exe'
        from_release=i==0 and previous.is_file()
        initial=lab/('previous' if from_release else 'desktop')
        if from_release:
            # Verify a real payload replacement independently of the version labels.
            for name in ('NSFW-Zip.exe','NSFW-ZipG.exe'):
                assert isolation.digest(initial/name)!=isolation.digest(lab/'desktop'/name), name
        run_wizard(chinese,i!=1,installer=previous if from_release else setup)
        isolation.verify()
        isolation.require(isolation.digest(folder/'NSFW-Zip.exe') == isolation.digest(initial/'NSFW-Zip.exe'),
                          'Unexpected detection executable')
        probe=subprocess.run([folder/'NSFW-Zip.exe','--detect-honeyview'],timeout=5)
        assert probe.returncode in (0,1)
        assert read(prefs,"HoneyviewDetected")==int(probe.returncode==0)
        if i<2:
            with winreg.CreateKey(userkey,db+"\\"+prefs) as key:
                winreg.SetValueEx(key,"UseHoneyview",0,winreg.REG_DWORD,i)
        assert read(classes+".zip")=="NSFW-Zip.zip"
        assert read(classes+r'NSFW-Zip.zip\shell\open\command')=='"'+str(folder/'NSFW-Zip.exe')+'" "%1"'
        assert read(classes+'.7z') is None
        assert (read(server)==str(folder/'NSFW-ZipShell.dll'))==(i!=1)
        assert (folder/'NSFW-ZipG.exe').is_file() and (lab/'Start'/'NSFW-Zip.lnk').is_file()
        def matches(source):
            return all((folder/path.relative_to(source)).read_bytes()==path.read_bytes()
                       for path in source.rglob('*') if path.is_file())
        assert matches(initial)
        if i<2:
            # Use prior binaries when available, otherwise simulate stale uninstall metadata.
            arp=r"Microsoft\Windows\CurrentVersion\Uninstall\NSFW-Zip"
            version=setup.name.split('-v',1)[1].split('-x64')[0]
            old_version=read(arp,"DisplayVersion")
            expected={"1.3.0":"1.2.0","1.4.1":"1.4.0"}[version] if from_release else version
            assert old_version==expected
            if not from_release:
                old_version="0.6.0"
                write(arp,old_version,"DisplayVersion")
            with winreg.CreateKey(userkey,db+"\\"+prefs) as key:
                winreg.SetValueEx(key,"ThumbnailSize",0,winreg.REG_DWORD,128)
                winreg.SetValueEx(key,"PermanentDelete",0,winreg.REG_DWORD,0)
            if i==0:
                # A locked uninstaller must stop the upgrade before replacing any files.
                notice=folder/'NOTICE.txt'
                notice.write_bytes(b"previous version")
                with (folder/'Uninstall.exe').open('rb'):
                    assert subprocess.run([setup,'/S'],timeout=10).returncode!=0
                assert notice.read_bytes()==b"previous version"
                assert read(arp,"DisplayVersion")==old_version
                print("PASS upgrade protection with an occupied uninstaller",flush=True)
            if i==0:
                shell=folder/'NSFW-ZipShell.dll'
                # No FILE_SHARE_DELETE: even the replacement must be blocked.
                with shell.open('rb'):
                    assert subprocess.run([setup,'/S'],timeout=10).returncode!=0
                assert notice.read_bytes()==b"previous version"
                assert read(arp,"DisplayVersion")==old_version
                # Keep a real image mapped like Explorer. Distinguish the old
                # bytes with a harmless PE overlay, without requiring an old release.
                previous=shell.read_bytes()+(b"" if from_release else b"old test version")
                shell.write_bytes(previous)
                unrelated=folder/'NSFW-ZipShell.dll.old.0'
                unrelated.write_bytes(b'unrelated')
                backup=folder/'NSFW-ZipShell.dll.old.1'
                dll=c.WinDLL(str(shell))
                try:
                    run_wizard(chinese,True,upgrade=True,mapped=True)
                    assert shell.read_bytes()==(lab/'desktop'/shell.name).read_bytes()
                    assert backup.read_bytes()==previous
                    assert read(arp,'ShellBackup.1')==1
                finally:
                    assert c.windll.kernel32.FreeLibrary(c.c_void_p(dll._handle))
                subprocess.run([setup,'/S'],timeout=10,check=True)
                assert read('', 'RestartConfirmed') is None  # Silent upgrade
                assert not backup.exists() and read(arp,'ShellBackup.1') is None
                assert unrelated.read_bytes()==b'unrelated'
                unrelated.unlink()
                print("PASS mapped shell upgrade, cleanup, unrelated file and exclusive lock",flush=True)
            else:
                run_wizard(chinese,False,upgrade=True)
            assert (folder/'NOTICE.txt').read_bytes()==(lab/'desktop/NOTICE.txt').read_bytes()
            assert read(arp,"DisplayVersion")==version
            assert matches(lab/'desktop')
            assert read(prefs,"ThumbnailSize")==128 and read(prefs,"PermanentDelete")==0
            if from_release: print("PASS",old_version,"release payload upgrade to build",version,flush=True)
            assert read(arp,"InstallLocation")==str(folder)
            assert read(arp,"UninstallString")=='"'+str(folder/'Uninstall.exe')+'"'
            assert (read(server)==str(folder/'NSFW-ZipShell.dll'))==(i!=1)
            assert read(classes+r"NSFW-Zip.zip","PreviousProgID")=="7-Zip.zip"
            assert read(prefs,"Preference")=="seed" and passwords.read_bytes()==b"synthetic test marker"
            assert read(prefs,"UseHoneyview")==i
            assert read(prefs,"HoneyviewDetected")==int(probe.returncode==0)
            print("PASS interactive upgrade with shell",i!=1,flush=True)
        if i==0:
            # Keep the DLL open without delete sharing. An unattended run must
            # fail before deleting settings or unregistering handlers.
            guard=lab/'uninstall-locked.exe'
            shutil.copyfile(folder/'Uninstall.exe',guard)
            with (folder/'NSFW-ZipShell.dll').open('rb'):
                result=subprocess.run('"'+str(guard)+'" /S _?='+str(folder),timeout=10)
                assert result.returncode!=0
            assert read(server)==str(folder/'NSFW-ZipShell.dll')
            assert (folder/'NSFW-Zip.exe').is_file() and read(prefs,"Preference")=="seed"
            print("PASS uninstall protection with an occupied DLL",flush=True)
            subprocess.run([setup,'/S'],timeout=10,check=True)
            assert read(classes+r"NSFW-Zip.zip","PreviousProgID")=="7-Zip.zip"
        write(classes+".rar",'Other.rar')
        if i==3:
            write(classes+".zip",'NSFW-Zip-Portable.zip')
            write(classes+"NSFW-Zip-Portable.zip",'NSFW-Zip.zip','PreviousProgID')
        marker=folder/'user-created.txt'
        marker.write_text('unrelated')
        uninstall(chinese,settings,vault)
        isolation.verify()
        assert marker.read_text()=='unrelated'
        marker.unlink()
        assert not list(folder.iterdir()),list(folder.iterdir())
        assert (read(prefs,"Preference") is None)==settings
        assert passwords.exists()!=vault
        if not vault:assert passwords.read_bytes()==b"synthetic test marker"
        assert read(r"Machine\Classes\.7z")=="Original.7z"
        assert read(r"Machine\Classes\NSFW-Zip.cab\shell\open\command")=="foreign path"
        assert read(classes+".rar")=='Other.rar'
        if i==3:
            assert read(classes+".zip")=='NSFW-Zip-Portable.zip'
            assert read(classes+'NSFW-Zip-Portable.zip','PreviousProgID')=='7-Zip.zip'
        else:assert read(classes+".zip")=="7-Zip.zip"
        assert read(classes+r".zip\OpenWithProgids","Bandizip.zip")=='keep'
        assert not read(server) and read(classes+r"*\shellex\ContextMenuHandlers\7-Zip")=='unchanged'
        assert read(classes+r"*\shellex\ContextMenuHandlers\NSFW-Zip-Portable")=='portable'
        assert not (lab/'Start'/'NSFW-Zip.lnk').exists()
        assert not read(r"Microsoft\Windows\CurrentVersion\Uninstall\NSFW-Zip","InstallLocation")
        print("PASS setup", "zh" if chinese else "en", "remove settings",settings,"remove vault",vault,flush=True)
if __name__=="__main__":suite()
