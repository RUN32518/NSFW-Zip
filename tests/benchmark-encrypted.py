"""Compare two existing x64 builds on the same inputs. Run from the repository root."""
import sys,os,runpy,statistics,hashlib,secrets,json
from pathlib import Path
import isolation
root=isolation.ROOT
sys.path.insert(0,str(root/'build/fixtures-lib'))
import pyzipper,py7zr
globals().update({k:v for k,v in runpy.run_path(str(root/'tests/test-extraction.py')).items() if not k.startswith("__")})
apps=[isolation.copy_portable(OUT/f'build-{i}',path,benchmark=True)
      for i,path in enumerate(a for a in sys.argv[1:] if a!='--smoke')]
assert len(apps)==2,"Pass the old and new application directories"
def engine(app):
    # Ignore only the linker timestamps in the COFF and debug headers.
    binary=bytearray((app/"7z.dll").read_bytes())
    pe=struct.unpack_from("<I",binary,60)[0]
    assert binary[pe:pe+4]==b"PE\0\0" and binary[pe+24:pe+26]==b"\x0b\x02"
    binary[pe+8:pe+12]=bytes(4)
    rva=struct.unpack_from("<I",binary,pe+24+112+6*8)[0]
    count=struct.unpack_from("<H",binary,pe+6)[0]
    base=pe+24+struct.unpack_from("<H",binary,pe+20)[0]
    for i in range(count):
        start,size,raw=struct.unpack_from("<III",binary,base+40*i+12)
        if start<=rva<start+size:
            stamp=raw+rva-start+4
            binary[stamp:stamp+4]=bytes(4)
            break
    return digest(binary)
assert engine(apps[0])==engine(apps[1]),"The two builds use different archive engines"
report={"builds":[dict(path=str(app),sha256=digest((app/"NSFW-ZipG.exe").read_bytes())) for app in apps],
        "samples":[]}

pw=secrets.token_hex(10)
block=(os.urandom(65536)+b'abc1'*16384)*8
def benchcase(name,unit,count,method):
    path=OUT/(name+('.7z' if method==7 else '.zip'))
    # Keep the original four samples for comparison, plus one with
    # non-repeating chunks so 7z cannot compress it to a tiny stream.
    data=(b"".join(os.urandom(524288)+bytes([i])*524288 for i in range(unit))
          if name=="lzma-mixed" else block*unit)
    check=hashlib.sha256(data).digest()
    if method==7:
        with py7zr.SevenZipFile(path,'w',password=pw,filters=[{'id':py7zr.FILTER_LZMA2,'preset':1},{'id':py7zr.FILTER_CRYPTO_AES256_SHA256}]) as f:
            f.writestr(data,'f0.bin')
    else:
        with pyzipper.AESZipFile(path,'w',encryption=pyzipper.WZ_AES,compression=method,compresslevel=1) as f:
            f.setpassword(pw.encode())
            for i in range(count): f.writestr('f%d.bin'%i,data)
    del data
    print(name,'compressed MiB',round(path.stat().st_size/2**20,2),flush=True)
    results=[[],[]]
    for j,active in enumerate([0,1,1,0,0,1,1,0,0,1,1,0]):
        dest=OUT/(name+str(j))
        p=subprocess.Popen([apps[active]/'NSFW-ZipG.exe','x','-y','-o'+str(dest),path],cwd=OUT)
        try:
            start=time.perf_counter()
            while True:
                w=next((h for h in windows(p.pid) if get(h,6311) and get(h,120)),None)
                if w:break
                if p.poll()!=None or time.perf_counter()-start>6:raise RuntimeError("input")
                time.sleep(.004)
            assert send(get(w,120),12,0,c.c_wchar_p(pw))
            start=time.perf_counter()
            user.PostMessageW(w,273,1,0)
            code=p.wait(25)
            wall=time.perf_counter()-start
            assert code==0,code
            if j>=2:results[active].append(round(wall,4))
            assert len(list(dest.iterdir()))==count
            for i in range(count):
                item=dest/('f%d.bin'%i)
                assert item.stat().st_size==unit*2**20
                if j<2 or j>=10:
                    with item.open("rb") as f: assert hashlib.file_digest(f,'sha256').digest()==check
                item.unlink()
            dest.rmdir()
        finally:
            if p.poll() is None:p.kill();p.wait()
    size=path.stat().st_size
    path.unlink()
    a,b=map(statistics.median,results)
    report["samples"].append(dict(name=name,originalMiB=unit*count,files=count,packedBytes=size,
                                   oldSeconds=results[0],newSeconds=results[1],oldMedian=a,newMedian=b,
                                   savedPercent=round(100*(1-b/a),1)))
    (OUT/"speed.json").write_text(json.dumps(report,indent=2),encoding="utf8")
    print(name,results,'medians',a,b,'saved',round(100*(1-b/a),1),'%',flush=True)
if '--smoke' in sys.argv:
    benchcase('smoke',1,1,0)
else:
    benchcase('multi',1,256,0)
    benchcase('single',256,1,0)
    benchcase('deflate',256,1,8)
    benchcase('lzma',128,1,7)
    benchcase('lzma-mixed',128,1,7)
