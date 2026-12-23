import bpy,sys,os,time,math
a=sys.argv[sys.argv.index('--')+1:];kind,res,frames,seed=a[0],int(a[1]),int(a[2]),int(a[3]);out=os.path.abspath(a[4]);V=dict(x.split('=') for x in a[5:]);G=lambda k,v:float(V.get(k,v));os.makedirs(out,exist_ok=True)
bpy.ops.wm.read_factory_settings(use_empty=True);S=bpy.context.scene;S.frame_start=1;S.frame_end=frames
S.render.fps=24
tall=kind=='fire'
bpy.ops.mesh.primitive_cube_add(size=1,location=(0,0,(.85 if tall else 1.0)));D=bpy.context.object;D.scale=(1.5,1.15,1.7) if tall else (2,2,2)
bpy.ops.object.transform_apply(location=False,rotation=False,scale=True)
bpy.ops.object.modifier_add(type='FLUID');m=D.modifiers[-1];m.fluid_type='DOMAIN';d=m.domain_settings
d.domain_type='GAS';d.resolution_max=res;d.cache_type='ALL';d.cache_directory=out;d.cache_data_format='OPENVDB';d.cache_frame_start=1;d.cache_frame_end=frames
d.use_adaptive_domain=False;d.vorticity=.35 if tall else .25;d.use_noise=False
try:d.openvdb_cache_compress_type='ZIP'
except Exception as e:print(e)
if tall:
    d.alpha=G('al',.6);d.beta=G('be',2.2);d.burning_rate=G('br',1.1);d.flame_vorticity=G('fv',.7);d.vorticity=G('vo',.35);d.flame_smoke=.15;d.flame_max_temp=2.6;d.flame_ignition=1.2
    d.use_dissolve_smoke=True;d.dissolve_speed=12
else:
    d.alpha=.12;d.beta=.5
def flow(loc,r,typ,vel=None,end=None,rough=.5):
    bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=4,radius=r,location=loc);o=bpy.context.object
    tx=bpy.data.textures.new('n','CLOUDS');tx.noise_scale=r*.55;tx.noise_depth=3
    dm=o.modifiers.new('d','DISPLACE');dm.texture=tx;dm.strength=r*rough;dm.texture_coords='GLOBAL'
    bpy.ops.object.modifier_add(type='FLUID');f=o.modifiers[-1];f.fluid_type='FLOW';f=f.flow_settings
    f.flow_type=typ;f.flow_behavior='INFLOW';f.subframes=2;f.surface_distance=.6;f.volume_density=1
    if typ!='SMOKE':f.fuel_amount=G('fu',1.1)
    f.temperature=1.4 if typ=='SMOKE' else 1.5
    f.use_texture=True;f.noise_texture=tx;f.texture_size=.35;f.texture_map_type='AUTO'
    if vel:f.use_initial_velocity=True;f.velocity_normal=vel[0];f.velocity_coord=vel[1:]
    if end:
        f.use_inflow=True;f.keyframe_insert('use_inflow',frame=1);f.keyframe_insert('use_inflow',frame=end);f.use_inflow=False;f.keyframe_insert('use_inflow',frame=end+1)
    tx_f=f;f.texture_offset=0;f.keyframe_insert('texture_offset',frame=1);f.texture_offset=frames*G('sp',.09);f.keyframe_insert('texture_offset',frame=frames)
    return o
import random;random.seed(seed)
if tall:
    for i in range(5):
        a_=i*2*math.pi/5+seed;flow((.34*math.cos(a_),.34*math.sin(a_),.16+.05*random.random()),(.12+.05*random.random())*G('r',1),'FIRE',(0,0,0,G('vz',.5)),None,1.3)
    flow((0,0,.2),.17*G('r',1),'FIRE',(0,0,0,1.1),None,.6)
else:
    for i in range(6):
        v=[random.gauss(0,1) for _ in range(3)];n=math.sqrt(sum(x*x for x in v));v=[x/n for x in v]
        flow((.2*v[0],.2*v[1],.85+.2*v[2]),.2+.06*random.random(),'SMOKE',(1.6,1.5*v[0],1.5*v[1],1.3*v[2]+.2),5,.9)
bpy.context.view_layer.objects.active=D;D.select_set(True);t=time.time()
bpy.ops.fluid.bake_all();print('BAKED',kind,time.time()-t)
