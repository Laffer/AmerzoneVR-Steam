"""Generate local whole-chapter walking surfaces from the installed scene."""
from pathlib import Path
from functools import lru_cache
from collections import Counter
import sys,re,json,struct,hashlib,time
import numpy as np
from WalkingScene import load_world,IDENTITY,multiply,transform_row,vec,box
from UnityPy.helpers.MeshHelper import MeshHandler
if sys.platform=='win32':
    import ctypes
    k=ctypes.WinDLL('kernel32');k.GetCurrentProcess.restype=ctypes.c_void_p
    k.SetPriorityClass.argtypes=[ctypes.c_void_p,ctypes.c_uint32]
    k.SetPriorityClass(k.GetCurrentProcess(),0x4000) # Only this offline exporter; keep it below the game.

CHAPTERS=('Chapter01_Lighthouse','Chapter02_Island','Chapter03_Puebla','Chapter04_River','Chapter05_Village','Chapter06_Swamps','Chapter07_Volcano')
RECORD=np.dtype([('vertices','<f4',(3,3)),('flags','<u4')])
assert RECORD.itemsize==40
ARCH=re.compile(r'floor|ground|terrain|landscape|island|wall|stairs?|step|ramp|platform|paving|pavement|grate|bridge|dock|tunnel|cliff|rock|ruin|stone|earth|mud|sand|cave|coque|plank|structure|facade|foundation|fortress|presbytere|church|hangar|temple|railing|fence|pillar|column|arkwood|beam|woodroot|burial|bank|boardwalk|slope',re.I)
EXCLUDE=re.compile(r'matte|painting|billboard|fake|lighting|lightoff|ledlight|lightswitch|shadowblock|shadowsblock|waterfall|waterplane|watermesh|seaweed|coral|spiderweb|foliage|vegetation|ground_plants|ground_rock_var|groundscatter|ivy|branches|grass|herb|clover|moss|leaves|feather|decal|vfx|particle|smoke|debris|rubble|props|decoration|cable|rope|pipe|wire',re.I)
MOVING=re.compile(r'^CTRL_|^MO_|^GCS_|^Puzzle_|moving|rotating|animated|transfoboat|hydramorph|hydraflot|flyingwing|capsuleelevator|aerialferry|zipline|launchpad',re.I)

def selected(parents):
    if not any(n.startswith('LB_Sector') for n in parents):return False
    if any(re.search(r'(?:^|[_\s])LOD[1-9]',n,re.I) for n in parents):return False
    if any(MOVING.search(n) for n in parents):return False
    # Static shells contain doors/ceilings too; movable leaves are separate objects.
    if re.search(r'door(?!frame)|ceiling|ceilling|roof|handle|lid|hatch',parents[0],re.I):return False
    if any(EXCLUDE.search(n) for n in parents):return False
    return bool(ARCH.search('/'.join(parents[:4])))

def build(data_path,chapter,output,seed_path=None):
    assert chapter in CHAPTERS
    started=time.perf_counter();env,world=load_world(data_path,chapter);objects=world.objects
    transforms={};renderers={};scripts={};node_trees=[];skipped=Counter();missing=[]
    for file_id,cab in [(0,world)]+[(i,env.get_cab(ref.path.rsplit('/',1)[-1])) for i,ref in enumerate(world.externals,1)]:
        if cab:
            for o in cab.objects.values():
                if o.type.name=='MonoScript':scripts[(file_id,o.path_id)]=o.parse_as_object().m_ClassName
    for o in objects.values():
        if o.type.name=='Transform':
            t=o.parse_as_object();transforms[t.m_GameObject.m_PathID]=o.path_id
        elif o.type.name=='MeshRenderer':
            r=o.parse_as_object();renderers[r.m_GameObject.m_PathID]=r
        elif o.type.name=='MonoBehaviour':
            t=o.read_typetree();ref=t.get('m_Script',{})
            if scripts.get((ref.get('m_FileID'),ref.get('m_PathID')))=='GameplayCamBox' and t.get('cameraType')==0:
                node_trees.append(t)
    @lru_cache(maxsize=None)
    def tr(path):return objects[path].parse_as_object()
    @lru_cache(maxsize=None)
    def matrix(path):
        if not path:return IDENTITY
        t=tr(path);return multiply(matrix(t.m_Father.m_PathID),transform_row(t))
    @lru_cache(maxsize=None)
    def hierarchy(path):
        if not path:return ()
        t=tr(path);return (objects[t.m_GameObject.m_PathID].peek_name(),*hierarchy(t.m_Father.m_PathID))
    @lru_cache(maxsize=64)
    def decode(file_id,path):
        cab=env.get_cab(world.externals[file_id-1].path.rsplit('/',1)[-1]) if file_id else world
        if not cab or path not in cab.objects:return None
        mesh=cab.objects[path].parse_as_object();v=MeshHandler(mesh,version=tuple(mesh.object_reader.version));v.process()
        return mesh,np.asarray(v.m_Vertices or (),dtype=np.float64)[:,:3],v.get_triangles()
    nodes=[]
    for n in node_trees:
        tid=transforms.get(n['m_GameObject']['m_PathID'])
        if not tid:continue
        m=matrix(tid);eye=[m[i][3] for i in range(3)];eye[1]+=0 if n.get('ignoreEyesHeight') else 1.7
        nodes.append(dict(name=n.get('techname',''),eye=eye,moves=bool(n.get('moves'))))
    node_positions=np.asarray([n['eye'] for n in nodes],dtype=np.float64)
    if not len(nodes):raise ValueError('No authored panoramic nodes')
    def near_bounds(lo,hi):
        return bool(np.any(np.all((node_positions+np.array([24,2,24])>=lo)&(node_positions-np.array([24,5,24])<=hi),axis=1)))
    records=[];included=[]
    for o in objects.values():
        if o.type.name!='MeshFilter':continue
        f=o.parse_as_object();gid=f.m_GameObject.m_PathID;tid=transforms.get(gid);r=renderers.get(gid)
        if not tid or r is None:continue
        parents=hierarchy(tid)
        if not selected(parents):skipped['selection']+=1;continue
        p=f.m_Mesh
        if not p.m_PathID:continue
        decoded=decode(p.m_FileID,p.m_PathID)
        if decoded is None:missing.append('/'.join(reversed(parents)));continue
        mesh,vertices,subsets=decoded
        batch=r.m_StaticBatchInfo
        if batch and batch.subMeshCount:
            m=matrix(r.m_StaticBatchRoot.m_PathID);subsets=subsets[batch.firstSubMesh:batch.firstSubMesh+batch.subMeshCount]
        else:m=matrix(tid)
        # Combined static batches share an AABB; the later triangle check uses actual subsets.
        aabb=box(m,vec(mesh.m_LocalAABB.m_Center),vec(mesh.m_LocalAABB.m_Extent))
        if not near_bounds(np.array([b[0] for b in aabb]),np.array([b[1] for b in aabb])):skipped['distant_mesh']+=1;continue
        faces=np.asarray([face for subset in subsets for face in subset if len(face)==3],dtype=np.int64)
        if not len(faces):continue
        mat=np.asarray(m);v=vertices@mat[:3,:3].T+mat[:3,3];tri=v[faces]
        normal=np.cross(tri[:,1]-tri[:,0],tri[:,2]-tri[:,0]);length=np.linalg.norm(normal,axis=1)
        finite=np.all(np.isfinite(tri),axis=(1,2))&(length>1e-6)
        vertical=np.divide(normal[:,1],length,out=np.zeros_like(length),where=length>1e-6)
        flags=np.where(vertical>=.6427876,1,np.where(np.abs(vertical)<.6427876,2,0)).astype(np.uint32)
        lo=np.min(tri,axis=1);hi=np.max(tri,axis=1);near=np.zeros(len(tri),dtype=bool)
        for node in node_positions:
            near|=np.all((node+np.array([24,2,24])>=lo)&(node-np.array([24,5,24])<=hi),axis=1)
        chosen=finite&(flags!=0)&near
        if not np.any(chosen):continue
        part=np.empty(np.count_nonzero(chosen),dtype=RECORD);part['vertices']=tri[chosen];part['flags']=flags[chosen];records.append(part)
        included.append(dict(name=parents[0],path='/'.join(reversed(parents)),triangles=len(part)))
        if len(included)%250==0:print(chapter,'objects',len(included),'triangles',sum(len(p) for p in records),flush=True)
    if chapter=='Chapter01_Lighthouse':
        seed=Path(seed_path) if seed_path else output.parent.parent/'Chapter01_Lighthouse.azwalk'
        d=seed.read_bytes();assert d[:8]==b'AZWALK1\0';records.insert(0,np.frombuffer(d[12:],dtype=RECORD))
    if not records:raise ValueError('No walking surfaces')
    data=np.concatenate(records);_,unique=np.unique(data.view('V40').reshape(-1),return_index=True);data=data[np.sort(unique)]
    if chapter=='Chapter01_Lighthouse':
        # Preserve even repeated records from the user's accepted seed mesh.
        # Deduplication applies to the added chapter coverage, not that baseline.
        values,counts=np.unique(records[0].view('V40').reshape(-1),return_counts=True)
        repeated=np.repeat(values,counts-1).view(RECORD)
        if len(repeated):data=np.concatenate([data,repeated])
    if len(data)>8000000:raise ValueError(f'Too many triangles: {len(data)}')
    output.parent.mkdir(parents=True,exist_ok=True);binary=struct.pack('<8sI',b'AZWALK1\0',len(data))+data.tobytes();output.write_bytes(binary)
    print(json.dumps(dict(chapter=chapter,triangles=len(data),bytes=len(binary),sha256=hashlib.sha256(binary).hexdigest().upper(),seconds=time.perf_counter()-started)),flush=True)

if __name__=='__main__':build(Path(sys.argv[1]),sys.argv[2],Path(sys.argv[3]))
