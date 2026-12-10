"""Package an explicit runtime allowlist, without personal or extracted game data."""
from pathlib import Path
import argparse, hashlib, re, struct, zipfile

FILES=(
    'Launch Amerzone VR.cmd','Setup Amerzone VR.cmd','AmerzoneVR.default.ini','README.md','THIRD-PARTY.md',
    'scripts/Setup.ps1','scripts/Launch.ps1','scripts/Runtime.ps1','scripts/prepare_walking.py',
    'scripts/WalkingAssets.py','scripts/WalkingScene.py','scripts/BuildLighthouse.py','scripts/BuildWalkingChapter.py',
    'scripts/requirements.in','scripts/requirements.lock','scripts/walking-hashes.json',
    'vendor/minhook/LICENSE.txt','vendor/openxr/LICENSE','vendor/openxr/COPYING.adoc',
    'vendor/dlss/LICENSE.txt','vendor/dlss/provenance.json',
    'vendor/python-wheels/tpk_ar-0.2.4-py3-none-any.whl','vendor/python-wheels/tpk_ar-LICENSE.txt','vendor/python-wheels/provenance.json',
)
BINARIES=('AmerzoneVR.dll','AmerzoneVRLauncher.exe','AmerzoneVRControl.exe','nvngx_dlss.dll')
def sha(data):return hashlib.sha256(data).hexdigest()
def private_debug_filename(data):
    """Normalize only the mod's unsigned PE CodeView debug filename."""
    result=bytearray(data);pe=struct.unpack_from('<I',data,0x3c)[0]
    assert data[pe:pe+4]==b'PE\0\0'
    count=struct.unpack_from('<H',data,pe+6)[0];optional=pe+24;size=struct.unpack_from('<H',data,pe+20)[0]
    assert struct.unpack_from('<H',data,optional)[0]==0x20b
    def raw(rva):
        for i in range(count):
            start=optional+size+i*40;virtual,base,length,offset=struct.unpack_from('<IIII',data,start+8)
            if base<=rva<base+max(virtual,length):return offset+rva-base
        raise ValueError('PE debug RVA is not mapped.')
    rva,length=struct.unpack_from('<II',data,optional+112+6*8)
    if not rva or not length:return data
    for offset in range(raw(rva),raw(rva)+length,28):
        kind,capacity,address,pointer=struct.unpack_from('<IIII',data,offset+12)
        if kind!=2 or capacity<25 or data[pointer:pointer+4]!=b'RSDS':continue
        first=pointer+24;last=data.index(b'\0',first,pointer+capacity)
        old=data[first:last];name=old.replace(b'\\',b'/').rsplit(b'/',1)[-1]
        result[first:last]=name+b'\0'*(len(old)-len(name))
    return bytes(result)
def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--binary-dir',required=True,type=Path)
    parser.add_argument('--version',default='0.1.1');parser.add_argument('--output-dir',type=Path)
    args=parser.parse_args();project=Path(__file__).resolve().parents[1]
    if not re.fullmatch(r'\d+\.\d+\.\d+(?:-[A-Za-z0-9.]+)?',args.version):raise ValueError('Invalid version.')
    output=(args.output_dir or project/'dist').resolve();output.mkdir(parents=True,exist_ok=True)
    name='AmerzoneVR-'+args.version+'-win64';archive=output/(name+'.zip')
    if archive.exists():raise FileExistsError('Archive already exists: '+str(archive))
    payload={name:(project/name).read_bytes() for name in FILES}
    for name in BINARIES:
        data=(args.binary_dir/name).read_bytes();payload[name]=private_debug_filename(data) if name in ('AmerzoneVR.dll','AmerzoneVRLauncher.exe') else data
    for name,data in payload.items():
        if name!='nvngx_dlss.dll':
            if re.search(rb'[A-Za-z]:[\\/](?:Users[\\/]|MODY VR[\\/])',data):raise ValueError('Private path in '+name)
    payload['SHA256SUMS.txt']=(''.join(sha(data)+'  '+name+'\n' for name,data in sorted(payload.items()))).encode('ascii')
    with zipfile.ZipFile(archive,'x',zipfile.ZIP_DEFLATED,compresslevel=9) as z:
        for filename,data in sorted(payload.items()):z.writestr('AmerzoneVR-'+args.version+'/'+filename,data)
    (output/(archive.name+'.sha256')).write_text(sha(archive.read_bytes())+'  '+archive.name+'\n',encoding='ascii')
    print(archive);print('Files:',len(payload),'SHA256:',sha(archive.read_bytes()))
if __name__=='__main__':main()
