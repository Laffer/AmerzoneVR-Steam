"""Generate and verify walking fallback data from the player's supported game."""
from pathlib import Path
import argparse, hashlib, json, struct, subprocess, sys

GAME_BUILDS={
    'GOG x64':{
        'Amerzone.exe':'FB2540CE79AC9114CD89A46E69A79E3FCA6618B23C1A3BD3706397332F50350D',
        'UnityPlayer.dll':'ADBBA26D38AC71482F5D71DAB1E5DA8751776CC0CF825CD87608A5C179CF4B53',
        'GameAssembly.dll':'6272F96D782CC1E77ACBE13F965E7285173847999FFF58FE94206227C8A9633E',
        'Amerzone_Data/il2cpp_data/Metadata/global-metadata.dat':'B1879663895E2D36CAEF911841FA50D5652A8382622ECDB0CE0F93ADA164A1B1',
    },
    'Steam x64':{
        'Amerzone.exe':'FB2540CE79AC9114CD89A46E69A79E3FCA6618B23C1A3BD3706397332F50350D',
        'UnityPlayer.dll':'ADBBA26D38AC71482F5D71DAB1E5DA8751776CC0CF825CD87608A5C179CF4B53',
        'GameAssembly.dll':'8E9068FE58564314DA5E30E727420BB6C7457A3B284962E7FA0A2DC17D3914CB',
        'Amerzone_Data/il2cpp_data/Metadata/global-metadata.dat':'21009A6CB7B1B35B2427C491488398BB72A71869800630D406E95E342766BDFF',
    },
}
def sha(path):
    digest=hashlib.sha256()
    with path.open('rb') as f:
        for block in iter(lambda:f.read(1024*1024),b''):digest.update(block)
    return digest.hexdigest().upper()
def valid(path,expected):
    if not path.is_file():return False
    with path.open('rb') as f:header=f.read(12)
    if len(header)!=12:return False
    magic,count=struct.unpack('<8sI',header)
    return magic==b'AZWALK1\0' and 0<count<=8000000 and path.stat().st_size==12+40*count and sha(path)==expected
def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--game',required=True,type=Path,help='Amerzone.exe or its folder')
    parser.add_argument('--output',type=Path,default=Path(__file__).resolve().parents[1])
    parser.add_argument('--check-only',action='store_true')
    args=parser.parse_args();game=args.game.resolve();game=game.parent if game.is_file() else game
    output=args.output.resolve();scripts=Path(__file__).resolve().parent
    actual={name:sha(game/name) for name in next(iter(GAME_BUILDS.values())) if (game/name).is_file()}
    build=next((name for name,files in GAME_BUILDS.items() if all(actual.get(file)==digest for file,digest in files.items())),None)
    if build is None:
        missing=next((name for name in next(iter(GAME_BUILDS.values())) if name not in actual),None)
        if missing:raise ValueError('Required game file is missing: '+missing)
        raise ValueError('Unsupported or modified Amerzone build. Detected hashes: '+json.dumps(actual,sort_keys=True))
    print('Detected '+build+'.',flush=True)
    expected=json.loads((scripts/'walking-hashes.json').read_text())
    pending=[name for name,digest in expected.items() if not valid(output/name,digest)]
    if args.check_only:
        print('Walking data ready.' if not pending else 'Walking data needs preparation.');return 0 if not pending else 3
    data=game/'Amerzone_Data/StreamingAssets/aa'
    if not (data/'catalog.json').is_file():raise ValueError('The installed game scene catalog is missing.')
    # Each chapter runs in its own process so decoded game assets and arrays
    # are released before the next chapter. Existing good data remains intact.
    for name in pending:
        target=output/name;target.parent.mkdir(parents=True,exist_ok=True)
        temporary=target.with_suffix('.azwalk.preparing')
        assert target.is_relative_to(output) and temporary.is_relative_to(output)
        chapter=target.stem
        print('Preparing '+chapter.replace('_',' ')+'...',flush=True)
        builder='BuildLighthouse.py' if '/' not in name else 'BuildWalkingChapter.py'
        arguments=[sys.executable,'-B',str(scripts/builder),str(data)]
        if builder=='BuildWalkingChapter.py':arguments.append(chapter)
        arguments.append(str(temporary))
        result=subprocess.run(arguments,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True)
        if result.returncode:
            print(result.stdout,file=sys.stderr)
            raise RuntimeError('Could not prepare '+chapter+' (helper exit '+str(result.returncode)+').')
        if not valid(temporary,expected[name]):raise ValueError('Generated walking data did not match the supported build: '+chapter)
        temporary.replace(target)
        print(chapter.replace('_',' ')+' ready.',flush=True)
    print('Walking data ready.',flush=True);return 0
if __name__=='__main__':
    try:sys.exit(main())
    except Exception as error:print('Walking setup failed: '+str(error),file=sys.stderr);sys.exit(1)

