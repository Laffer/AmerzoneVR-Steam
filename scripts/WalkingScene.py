"""Shared scene transforms and dependency loading for local walking data."""
from functools import lru_cache
from itertools import product
from WalkingAssets import UnityBundle, load_scene, scene_bundles
from UnityPy.streams import EndianBinaryReader

def vec(value):
    return (value.x, value.y, value.z)

def transform_row(t):
    x, y, z, w = (getattr(t.m_LocalRotation, k) for k in "xyzw")
    sx, sy, sz = vec(t.m_LocalScale)
    tx, ty, tz = vec(t.m_LocalPosition)
    return (
        ((1 - 2 * (y*y + z*z)) * sx, 2 * (x*y - z*w) * sy, 2 * (x*z + y*w) * sz, tx),
        (2 * (x*y + z*w) * sx, (1 - 2 * (x*x + z*z)) * sy, 2 * (y*z - x*w) * sz, ty),
        (2 * (x*z - y*w) * sx, 2 * (y*z + x*w) * sy, (1 - 2 * (x*x + y*y)) * sz, tz),
        (0.0, 0.0, 0.0, 1.0),
    )

IDENTITY = ((1., 0., 0., 0.), (0., 1., 0., 0.), (0., 0., 1., 0.), (0., 0., 0., 1.))

def multiply(a, b):
    columns = tuple(zip(*b))
    return tuple(tuple(sum(x*y for x,y in zip(row,column)) for column in columns) for row in a)

def point(matrix, xyz):
    return tuple(sum(x*y for x,y in zip(row,(*xyz,1.0))) for row in matrix[:3])

def box(matrix, center, extents):
    corners = [point(matrix, tuple(c+sign*e for c,e,sign in zip(center,extents,signs)))
               for signs in product((-1,1),repeat=3)]
    return tuple((min(axis),max(axis)) for axis in zip(*corners))

def overlap(bounds, position, horizontal=2.0, vertical=4.0):
    x,y,z = position
    return (bounds[0][0] <= x+horizontal and bounds[0][1] >= x-horizontal
        and bounds[2][0] <= z+horizontal and bounds[2][1] >= z-horizontal
        and bounds[1][0] <= y+1.5 and bounds[1][1] >= y-vertical)

def load_world(root, chapter):
    env, world = load_scene(root, chapter)
    dependencies = {p.path.rsplit("/",1)[-1] for p in world.externals}
    for path in scene_bundles(root, chapter):
        bundle = UnityBundle(path)
        for name in dependencies.intersection(bundle.members):
            if env.get_cab(name):
                continue
            env.load_file(bundle.open(name), name=name, is_dependency=True)
            for resource in (name+".resS",name+".resource"):
                if resource in bundle.members:
                    env.register_cab(resource, EndianBinaryReader(bundle.open(resource)))
    return env, world
