"""Build local, static walking geometry from the installed lighthouse chapter."""

import math
from functools import lru_cache
from pathlib import Path
import struct
import sys

from WalkingScene import IDENTITY, box, load_world, multiply, point, transform_row, vec
from UnityPy.helpers.MeshHelper import MeshHandler

MAGIC = b"AZWALK1\0"
COMBINED_TUNNEL_SHELLS = frozenset((
    "LighthouseWalls01HigherTunnel01Entrance",
    "LighthouseWalls01HigherTunnel01JunctionRoom",
    "LighthouseWalls01HigherTunnel01Tunnel",
    "LighthouseWalls01LowerTunnel01ElevatorRoom",
    "LighthouseWalls01LowerTunnel01JunctionRoom",
    "LighthouseWalls01LowerTunnel01Tunnel",
))


def basement_modular(name, parents):
    return (name.startswith(("WallLowIndustrial", "PueblaWall"))
            and "Structure" in parents
            and any(part.startswith("LB_Sector_") and any(term in part.lower() for term in ("tunnel", "basement", "cave", "elevator")) for part in parents))


def surface_kind(name, parents):
    """Choose architectural surfaces. Moving doors, props and FX use native collision."""
    if any(part.startswith(("LOD1", "LOD2", "LOD3")) for part in parents):
        return None
    # The basement has separate baked architecture families. These were absent
    # from the tower-only whitelist even though they are in the same chapter.
    if name.startswith(("LighthouseWalls", "LighthouseBasement")) or basement_modular(name, parents):
        lower = name.lower()
        if any(part in lower for part in ("ceiling", "ceilling", "handle", "postpro", "roof", "shadow")):
            return None
        if "door" in lower and not any(part in lower for part in ("doorframe", "door_frame")):
            return None
        # These exact baked scene meshes contain both the floor and walls.
        # Floor/obstacle flags are decided per triangle from its world normal.
        if name in COMBINED_TUNNEL_SHELLS:
            return "walkable"
        if any(part in lower for part in ("floor", "grate", "step", "stair", "paving", "pavement", "slab")):
            return "walkable"
        if any(part in lower for part in ("wall", "railing", "rail", "pillar", "column", "beam", "doorframe")):
            return "obstacle"
        return None
    if not name.startswith(("Lighthouse", "MeshMerge_Lighthouse")):
        return None
    if any(part in name for part in ("Ceiling", "Ceilling", "Handle", "Door01", "PostPro", "Roof")):
        return None
    if name.startswith(("LighthouseInterior", "LighthouseExterior", "LighthouseCourt")):
        if any(part in name for part in ("Floor", "Grate", "Step", "Stairs", "Paving", "Pavement", "Slab")):
            return "walkable"
        if any(part in name for part in ("Wall", "Railing", "Pillar", "Doorframe")):
            return "obstacle"
    if name.startswith("MeshMerge_LighthouseExteriorRailing"):
        return "obstacle"
    return None


def build(data_path, output):
    env, world = load_world(data_path, "Chapter01_Lighthouse")
    objects = world.objects
    transforms, renderers = {}, {}

    @lru_cache(maxsize=None)
    def local_transform(path_id):
        return objects[path_id].parse_as_object()

    @lru_cache(maxsize=None)
    def world_transform(path_id):
        if not path_id:
            return IDENTITY
        local = local_transform(path_id)
        return multiply(world_transform(local.m_Father.m_PathID), transform_row(local))

    @lru_cache(maxsize=None)
    def object_name(path_id):
        return objects[path_id].peek_name()

    @lru_cache(maxsize=None)
    def hierarchy(path_id):
        if not path_id:
            return ()
        local = local_transform(path_id)
        return (object_name(local.m_GameObject.m_PathID), *hierarchy(local.m_Father.m_PathID))

    @lru_cache(maxsize=256)
    def decode(file_id, path_id):
        cab = env.get_cab(world.externals[file_id-1].path.rsplit("/", 1)[-1]) if file_id else world
        if not cab or path_id not in cab.objects:
            return None
        mesh = cab.objects[path_id].parse_as_object()
        vertices = MeshHandler(mesh, version=tuple(mesh.object_reader.version))
        vertices.process()
        return mesh, vertices.m_Vertices or (), vertices.get_triangles()

    for obj in objects.values():
        if obj.type.name == "Transform":
            local = local_transform(obj.path_id)
            transforms[local.m_GameObject.m_PathID] = obj.path_id
        elif obj.type.name == "MeshRenderer":
            renderer = obj.parse_as_object()
            renderers[renderer.m_GameObject.m_PathID] = renderer

    data = bytearray()
    included = set()
    missing = set()
    counts = [0, 0]
    for obj in objects.values():
        if obj.type.name != "MeshFilter":
            continue
        mesh_filter = obj.parse_as_object()
        object_id = mesh_filter.m_GameObject.m_PathID
        transform_id = transforms.get(object_id)
        if not transform_id or object_id not in renderers:
            continue
        parents = hierarchy(transform_id)
        if not parents or not any(part.startswith("LB_Sector_") for part in parents):
            continue
        kind = surface_kind(parents[0], parents)
        if not kind:
            continue
        mesh_ref = mesh_filter.m_Mesh
        if not mesh_ref.m_PathID:
            continue
        decoded = decode(mesh_ref.m_FileID, mesh_ref.m_PathID)
        if not decoded:
            missing.add(parents[0])
            continue
        mesh, vertices, subsets = decoded
        renderer = renderers[object_id]
        batch = renderer.m_StaticBatchInfo
        if batch and batch.subMeshCount:
            matrix = world_transform(renderer.m_StaticBatchRoot.m_PathID)
            subsets = subsets[batch.firstSubMesh:batch.firstSubMesh+batch.subMeshCount]
        else:
            matrix = world_transform(transform_id)
        bounds = box(matrix, vec(mesh.m_LocalAABB.m_Center), vec(mesh.m_LocalAABB.m_Extent))
        basement = parents[0].startswith(("LighthouseWalls", "LighthouseBasement")) or basement_modular(parents[0], parents)
        if not basement and any(bounds[axis][1] < minimum or bounds[axis][0] > maximum for axis, (minimum, maximum) in
               enumerate(((-25, 25), (-12, 50), (-26, 26)))):
            continue
        transformed = {}
        for subset in subsets:
            for face in subset:
                if len(face) != 3:
                    continue
                for index in face:
                    if index not in transformed:
                        transformed[index] = point(matrix, vertices[index][:3])
                a, b, c = [transformed[index] for index in face]
                ab = tuple(v - u for u, v in zip(a, b))
                ac = tuple(v - u for u, v in zip(a, c))
                normal = (ab[1]*ac[2]-ab[2]*ac[1], ab[2]*ac[0]-ab[0]*ac[2], ab[0]*ac[1]-ab[1]*ac[0])
                length = math.sqrt(sum(value*value for value in normal))
                if length < 1e-6:
                    continue
                vertical = normal[1] / length
                flags = 0
                if kind == "walkable" and vertical >= .64:
                    flags |= 1
                if abs(vertical) < .64:
                    flags |= 2
                if not flags:
                    continue
                if max(abs(value) for vertex in (a, b, c) for value in vertex) > 128:
                    continue
                data.extend(struct.pack("<9fI", *a, *b, *c, flags))
                included.add(parents[0])
                counts[flags-1] += 1

    if not counts[0] or not counts[1]:
        raise ValueError("The lighthouse geometry has no valid floor or obstacle surfaces")
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(struct.pack("<8sI", MAGIC, sum(counts)) + data)
    print(f"{len(included)} objects, {counts[0]} floor triangles, {counts[1]} obstacle triangles")
    print(f"{len(missing)} unresolved selected objects:", sorted(missing)[:15])
    print(output, output.stat().st_size)


if __name__ == "__main__":
    build(Path(sys.argv[1]), Path(sys.argv[2]))
