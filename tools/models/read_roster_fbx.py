"""Blender import bridge for the three FBX roster donors."""
import bpy
import json
from pathlib import Path
import sys

kind, source, output=sys.argv[-3:]
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.fbx(filepath=source)
selections={
    'nomad':(['Uaz'],(.895/.719,1.02,2.60/2.338),(.00,.251,-.043)),
    'tundra':(['Soviet offroad vehicle body.002'],(.895/1.12,.77,-2.60/3.607),(0.,-.103,0.)),
    'solstice':(['Car.001','Bumper','Wing'],(21.3,18.3,2.60/.131),(.0,-.0015,-.039)),
}
names,(sx,sh,sz),(x0,z0,y0)=selections[kind]
out=[]
for name in names:
    ob=bpy.data.objects[name]
    mesh=ob.data
    mesh.calc_loop_triangles()
    uv=mesh.uv_layers.active
    for tri in mesh.loop_triangles:
        corners=[]
        for i in (reversed(tri.loops) if sz>0 else tri.loops):
            p=ob.matrix_world@mesh.vertices[mesh.loops[i].vertex_index].co
            tex=tuple(uv.data[i].uv) if uv else (0.,0.)
            corners.append([(p.x-x0)*sx,(p.z-y0)*sh,(p.y-z0)*sz,*tex])
        out.append([mesh.materials[tri.material_index].name,corners])
Path(output).write_text(json.dumps(out,separators=(',',':')))
