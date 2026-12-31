"""Cross-width volume names, using only generated archives in a private portable copy."""
import runpy
import struct
import zlib
from pathlib import Path
globals().update({k:v for k,v in runpy.run_path(str(Path(__file__).with_name("test-inspect.py"))).items() if not k.startswith("__")})
isolation.require(vault==APP/'Config'/'Passwords.dat' and not vault.exists(),'Fresh test vault required')

def rar(d,count,width=1,version=3,base='set'):
    # One stored file split into RAR 3.x or 5 volumes. Non-final parts carry
    # packed CRCs, the final part carries the entire file CRC.
    def header(kind,flags,data=b''):
        h=struct.pack('<BHH',kind,flags,7+len(data))+data
        return struct.pack('<H',zlib.crc32(h)&65535)+h
    def vint(n):
        return bytes([n]) if n<128 else bytes([128|(n&127)])+vint(n>>7)
    def header5(data):
        h=vint(len(data))+data
        return struct.pack('<I',zlib.crc32(h))+h
    paths=[]
    payload=bytes(range(count))*64
    name=b'content.bin'
    for i in range(count):
        part=payload[i*64:i*64+64]
        more=i+1<count
        crc=zlib.crc32(part if more else payload)
        if version==5:
            main=header5(bytes([1,0,3])+vint(i))
            flags=2|(8 if i else 0)|(16 if more else 0)
            record=bytes([2,flags,len(part),4])+vint(len(payload))+bytes([32])
            file=header5(record+struct.pack('<I',crc)+bytes([0,0,len(name)])+name)
            raw=b'Rar!\x1a\x07\x01\x00'+main+file+part+header5(bytes([5,0,more]))
        else:
            main=header(0x73,0x11|(0x100 if not i else 0),bytes(6))
            record=struct.pack('<IIBIIBBHI',len(part),len(payload),2,crc,
                               0x58210000,20,0x30,len(name),32)+name
            file=header(0x74,0x8000|int(i>0)|(2 if more else 0),record)
            raw=b'Rar!\x1a\x07\x00'+main+file+part+header(0x7b,int(more))
        path=d/f'{base}.part{i+1:0{width}}.rar'
        path.write_bytes(raw)
        paths.append(path)
    return paths,payload

def preview_sources(paths,pattern='*.rar'):
    d=paths[0].parent
    before=tree(d)
    p=subprocess.Popen([g,'x','-ad',pattern],cwd=d)
    try:
        w=wait_for(p.pid,lambda h:get(h,6600))
        select(w,104,2)
        put(get(w,100),d/'out')
        click(w,6600)
        v=wait_for(p.pid,lambda h:get(h,6602) and (user.IsWindowEnabled(get(h,1)) or
            any(word in label(get(h,6607)) for word in ('缺少','首卷','Missing volume','first volume'))))
        box=get(v,6608)
        names=[]
        for i in range(send(box,0x146,0,None)):
            text=c.create_unicode_buffer(32768)
            send(box,0x148,i,text)
            names.append(Path(text.value).name)
        enabled=bool(user.IsWindowEnabled(get(v,1)))
        summary=label(get(v,6607))
        click(v,2)
        wait_for(p.pid,lambda h:h==w and user.IsWindowEnabled(w))
        click(w,2)
        p.wait(5)
        assert tree(d)==before
        return names,enabled,summary
    finally:
        if p.poll() is None:p.kill();p.wait()
        isolation.verify()

def board(paths):
    d=paths[0].parent
    gate=d/'A.zip'
    make('gate','a.txt',pw=other.encode()).rename(gate)
    p=subprocess.Popen([g,'--here',gate,*reversed(paths)],cwd=d)
    try:
        pw=wait_for(p.pid,lambda h:get(h,6312) and 'A.zip' in label(get(h,6312)))
        w=wait_for(p.pid,lambda h:get(h,6500))
        send(get(w,6500),245,0,None)
        wait_for(p.pid,lambda h:h==w and send(get(w,6504),0x1004,0,None)>0)
        count=send(get(w,6504),0x1004,0,None)
        summary=label(get(w,6501))
        choose(pw,6307,65001)
        put(get(pw,120),other)
        click(pw)
        wait_for(p.pid,lambda h:h==w and '关闭' in label(get(w,2)))
        assert '完成 2/2' in label(get(w,6501))
        user.PostMessageW(w,16,0,0)
        assert p.wait(5)==0
        return count,summary
    finally:
        if p.poll() is None:p.kill();p.wait()
        isolation.verify()

def complete(count,width,version):
    d=fixture(f'rar-{version}-{count}-{width}')
    paths,data=rar(d,count,width,version)
    first,last=paths[0],paths[-1]
    names,enabled,summary=preview_sources(paths)
    assert enabled and names==[first.name] and '1 个文件' in summary,(names,summary)
    # A neighbour on disk cannot silently substitute for the selected input.
    before=tree(d)
    names,enabled,summary=preview_sources(paths,last.name)
    assert names==[last.name] and not enabled and first.name in summary,summary
    messages=execute(['--here',last,'--delete'],False)
    assert first.name in '\n'.join(messages) and tree(d)==before
    # An extra matching path and a lookalike with different padding do not
    # belong to the engine's confirmed set, even if both are on disk.
    extra=d/f'set.part{count+1:0{width}}.rar'
    decoy=d/'set.part0001.rar'
    for p in (extra,decoy):p.write_bytes(b'keep')
    execute(['--here',*reversed(paths),'--delete'])
    assert (d/'content.bin').read_bytes()==data
    assert not any(p.exists() for p in paths)
    assert extra.read_bytes()==decoy.read_bytes()==b'keep'
    isolation.verify()
    print('PASS extraction, preview, selection and deletion',version,first.name,last.name,flush=True)

def gap(index,width,version):
    d=fixture(f'gap-{index}-{width}')
    paths,_=rar(d,100,width,version)
    missing=paths[index-1]
    missing.rename(d/'absent')
    before=tree(d)
    names,enabled,summary=preview_sources(paths)
    assert not enabled and missing.name in summary,summary
    if index>1:
        assert names==[paths[0].name] and '缺少分卷' in summary
        execute(['--here',paths[0],'--delete'],False)
    else:
        assert '可能的首卷' in summary
        message='\n'.join(execute(['--here',paths[-1],'--delete'],False))
        assert '可能的首卷' in message and missing.name in message
    after=tree(d)
    assert all(after.get(k)==v for k,v in before.items())
    isolation.verify()
    print('PASS incomplete set, read-only preview and retention',missing.name,flush=True)

def groups():
    paths,data=rar(fixture('board'),100,1,5)
    count,summary=board(paths)
    assert count==2 and '0/2' in summary,summary
    assert (paths[0].parent/'content.bin').read_bytes()==data
    assert all(p.is_file() for p in paths)
    # The leading zero in 010 requires three digits, even with part1 present.
    d=fixture('padding')
    paths,_=rar(d,10)
    padded=d/'set.part010.rar'
    padded.write_bytes(b'keep')
    names,enabled,_=preview_sources(paths)
    assert set(names)=={paths[0].name,padded.name},names
    hint='\n'.join(execute(['--here',padded],False))
    assert 'set.part001.rar' in hint and 'set.part1.rar' not in hint
    # Two plausible first volumes must stay distinct. Ambiguous hints cannot
    # treat one as proven, or authorize deletion of either group.
    second=d/'set.part01.rar'
    second.write_bytes(b'keep')
    before=tree(d)
    hint='\n'.join(execute(['--here',paths[-1],'--delete'],False))
    assert '可能的首卷' in hint and paths[0].name in hint and second.name in hint
    assert tree(d)==before
    isolation.verify()
    print('PASS initial board count, padding and ambiguous first volumes',flush=True)

def edge_cases():
    d=fixture('unopened')
    paths,data=rar(d,10)
    extra=d/'set.part11.rar'
    extra.write_bytes(b'not opened')
    execute(['--here',*paths,extra,'--delete'],False)
    assert (d/'content.bin').read_bytes()==data
    assert extra.read_bytes()==b'not opened' and not any(p.exists() for p in paths)
    isolation.verify()
    print('PASS selected but unopened continuation retained',flush=True)

    d=fixture('navigation')
    paths,_=rar(d,100,2,5)
    following=d/'z.zip'
    writezip(following,[('next.txt','ok')])
    p=subprocess.Popen([APP/'NSFW-Zip.exe',paths[0]],cwd=d)
    try:
        main=wait_for(p.pid,lambda h:str(paths[0]) in label(h) and 'NSFW-Zip' in label(h))
        for command,target in [(742,following),(741,paths[0])]:
            click(main,command)
            wait_for(p.pid,lambda h:h==main and target.name in label(h))
        user.PostMessageW(main,16,0,0)
        assert p.wait(5)==0
    finally:
        if p.poll() is None:p.kill();p.wait()
        isolation.verify()
    print('PASS adjacent navigation skips the entire set',flush=True)

    winreg.SetValueEx(key,'Lang',0,winreg.REG_SZ,'en')
    isolation.verify()
    try:
        missing=paths[9]
        missing.rename(d/'absent')
        _,enabled,summary=preview_sources(paths)
        assert not enabled and 'Missing volume' in summary and missing.name in summary,summary
        paths[0].rename(d/'absent-first')
        _,enabled,summary=preview_sources(paths,paths[-1].name)
        assert not enabled and 'Possible first volumes' in summary and paths[0].name in summary,summary
    finally:
        winreg.SetValueEx(key,'Lang',0,winreg.REG_SZ,'zh-cn')
        isolation.verify()
    print('PASS English missing and ambiguous volume hints',flush=True)

def numeric():
    d=fixture('numbers')
    z=d/'source.zip'
    data=bytes(range(100))*199
    with zipfile.ZipFile(z,'w') as f:f.writestr('n.txt',data)
    raw=z.read_bytes()
    paths=[d/f'sample.zip.{n+1:03}' for n in range(1000)]
    for i,path in enumerate(paths):
        path.write_bytes(raw[20*i:20*i+20] if i!=999 else raw[20*i:])
    names,enabled,summary=preview_sources(paths,'sample.zip.*')
    assert enabled and names==[paths[0].name],(names,summary)
    hint='\n'.join(execute(['--here',paths[-1]],False))
    assert paths[0].name in hint and 'sample.zip.0001' not in hint
    execute(['--here',paths[0],'--delete'])
    assert (d/'n.txt').read_bytes()==data and z.read_bytes()==raw
    assert not any(p.exists() for p in paths)
    isolation.verify()
    print('PASS numeric split .001 through .1000',flush=True)

if __name__=='__main__':
    try:
        start()
        isolation.verify()
        for case in [(9,1,3),(10,1,3),(100,1,3),(100,1,5),(100,2,5),(100,3,3)]:
            complete(*case)
        for case in [(1,1,3),(10,1,3),(99,2,5),(100,1,5)]:
            gap(*case)
        groups()
        edge_cases()
        numeric()
        assert not vault.exists()
    finally:
        reset()
        isolation.verify()
