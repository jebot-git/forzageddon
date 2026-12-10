"""Fit rally equipment to the chassis surface in game coordinates (metres)."""
from dataclasses import dataclass
import math

@dataclass(frozen=True)
class Fit:
    rear: str                 # wing, roof rails, bed rails, vintage trim or cage kit
    mount_z: float            # rear blade station or centre of roof/bed
    span: float               # half-width of gear mounting points
    wheel: str
    lamp_y: float             # centre of auxiliary lighting at the nose

FITS={
    'rally':Fit('wing',-1.42,.58,'rally',.82),
    'coupe':Fit('wing',-1.71,.59,'split',.73),
    'larch':Fit('rack',-.65,.65,'steel',.83),
    'meridian':Fit('wing',-1.92,.56,'classic',.73),
    'pika':Fit('wing',-1.34,.57,'rally',.82),
    'kestrel':Fit('rack',-.39,.68,'steel',.87),
    'union':Fit('wing',-2.02,.58,'steel',.86),
    'brass':Fit('vintage',-.18,.66,'classic',.73),
    'parcel':Fit('rack',-.57,.72,'steel',.90),
    'nomad':Fit('rack',-.70,.68,'steel',.94),
    'tundra':Fit('cage',-.71,.78,'rally',1.10),
    'solstice':Fit('wing',-1.78,.57,'split',.66),
    'breakwater':Fit('bed',-1.46,.92,'steel',.79),
    'switchback':Fit('wing',-1.49,.62,'fan',.84),
    'outrider':Fit('bed',-1.49,.92,'rally',.98),
    'vector':Fit('wing',-1.94,.76,'fan',.43),
}

class Shell:
    """Ray intersections used to locate roof pads, bumper brackets and sill guards."""
    def __init__(self,model):
        self.triangles=[]
        for tag,(vertices,faces) in model.parts.items():
            if not tag.startswith('common__'): continue
            self.triangles.extend(tuple(vertices[i] for i in tri) for tri in faces)
        all_points=[p for tri in self.triangles for p in tri]
        self.lo=tuple(min(p[i] for p in all_points) for i in range(3))
        self.hi=tuple(max(p[i] for p in all_points) for i in range(3))
        self.cache={}

    def hit(self,axis,u,v,side):
        key=axis,round(u,5),round(v,5),side
        if key in self.cache: return self.cache[key]
        i,j=((1,2),(0,2),(0,1))[axis]
        hits=[]
        for a,b,c in self.triangles:
            if u<min(a[i],b[i],c[i]) or u>max(a[i],b[i],c[i]) or v<min(a[j],b[j],c[j]) or v>max(a[j],b[j],c[j]): continue
            dx,dy=b[i]-a[i],b[j]-a[j]
            ex,ey=c[i]-a[i],c[j]-a[j]
            det=dx*ey-dy*ex
            if abs(det)<.0000001: continue
            s=((u-a[i])*ey-(v-a[j])*ex)/det
            t=(dx*(v-a[j])-dy*(u-a[i]))/det
            if min(s,t,1-s-t)>=-.00001: hits.append(a[axis]+s*(b[axis]-a[axis])+t*(c[axis]-a[axis]))
        value=(max(hits) if side>0 else min(hits)) if hits else None
        self.cache[key]=value
        return value

    def roof(self,x,z):
        y=self.hit(1,x,z,1)
        if y is None: raise ValueError(f'No roof mounting pad at {x=},{z=}')
        return y

    def nose(self,x,y):
        z=self.hit(2,x,y,1)
        if z is None: raise ValueError(f'No nose mounting point at {x=},{y=}')
        return z


def source(name,shell,box,cylinder):
    spec=FITS[name]
    code=[]
    def B(group,mat,tag,center,dims,bevel=0,rot=None):
        code.append(box(f'{group}__{mat}__{tag}',center,dims,bevel,rot))
    def C(group,mat,tag,center,radius,length,axis,segs=12):
        code.append(cylinder(f'{group}__{mat}__{tag}',center,radius,length,axis,segs))
    def strut(group,mat,tag,x,y0,z0,y1,z1,width,depth):
        length=math.hypot(y1-y0,z1-z0)
        angle=math.degrees(math.atan2(z1-z0,y1-y0))
        B(group,mat,tag,(x,(y0+y1)/2,(z0+z1)/2),(width,length+.030,depth),min(.013,width*.14),(angle,0,0))
    def pad(group,tag,x,z):
        y=shell.roof(x,z)
        B(group,'graphite','pad'+tag,(x,y+.010,z),(.15,.040,.18),.018)
        return y

    # Club, Sport and Works are mutually exclusive. Each family has one rear
    # installation, with mounts embedded in the sampled shell at both ends.
    for n,kit in enumerate(('club','sport','works')):
        if spec.rear=='wing':
            y0=max(shell.roof(side*spec.span,spec.mount_z) for side in (-1,1))
            overhang=min(.47,max(.06,spec.mount_z-shell.lo[2]+.025))
            z=spec.mount_z-(.20+.22*n)*overhang
            # Clear the centre of bowed roofs as well as both mounting pads.
            centre=shell.roof(0,spec.mount_z)
            y=max(y0,centre)+(.071,.17,.285)[n]
            width=(1.34,1.64,1.88)[n]*(1.09 if name in ('vector','switchback') else 1)
            chord=(.135,.19,.245)[n]
            B(kit,'paint' if n<2 else 'graphite','blade',(0,y,z),(width,.053,chord),.018,(6,0,0))
            for side,tag in [(-1,'l'),(1,'r')]:
                x=side*spec.span
                ys=pad(kit,tag,x,spec.mount_z)
                strut(kit,'graphite','stay'+tag,x,ys,spec.mount_z,y-.014,z,.055,.092)
                if n: B(kit,'graphite','end'+tag,(side*(width*.5-.026),y+.009,z),(.047,.105+.032*n,chord+.067),.012)
        elif spec.rear in ('rack','bed','cage'):
            bed=spec.rear=='bed';cage=spec.rear=='cage'
            if cage:
                # The roll bar has a real cross-tube and the aft pads are on
                # the body sills beyond the rear seats.
                z0,z1=(-.714,-1.62); span=.84
            else:
                z0,z1=spec.mount_z+(.43 if bed else .55),spec.mount_z-(.48 if bed else .56)
                span=spec.span
            for side,tag in [(-1,'l'),(1,'r')]:
                x=side*span
                a=pad(kit,tag+'f',x,z0);b=pad(kit,tag+'b',x,z1)
                # Two low rub strips on Club, elevated rack/bed rails on upgrade.
                rise=(.037,.103,.15)[n]
                for mark,z,y in [('f',z0,a),('b',z1,b)]:
                    B(kit,'alloy','foot'+tag+mark,(x,y+rise*.5,z),(.075,rise+.016,.085),.012)
                strut(kit,'graphite','rail'+tag,x,a+rise,z0,b+rise,z1,.067,.067)
            for k,t in enumerate((() if n==0 else ((.17,.83) if n==1 else (.04,.35,.66,.96)))):
                z=z0+t*(z1-z0)
                heights=[]
                for x in (-span,span):
                    heights.append(shell.roof(x,z0)*(1-t)+shell.roof(x,z1)*t)
                B(kit,'alloy','cross'+str(k),(0,max(heights)+rise+.038,z),(span*2+.10,.058,.074),.012)
        else:
            # Vintage model retains its external fenders and running boards.
            for side,tag in [(-1,'l'),(1,'r')]:
                x=side*.80
                y=shell.roof(x,-.1)
                B(kit,'graphite','board'+tag,(x,y+.035,-.15),(.20,.045,.66),.016)
                for k in range(n+1):
                    B(kit,'bronze','boardrib'+tag+str(k),(x+side*(k-1)*.056,y+.066,-.15),(.025,.025,.59),.005)
            if n:
                for side,tag in [(-1,'l'),(1,'r')]:
                    x=side*.66
                    z=shell.nose(x,1.12)
                    C(kit,'bronze','marker'+tag,(x,1.12,z+.047),.077,.106,'z')
                    C(kit,'lamp','markerface'+tag,(x,1.12,z+.108),.061,.012,'z')

    # A shield tucks beneath the front body, inboard of the canards. Its rear
    # edge intersects two mounted rails; it never sits ahead of the grille.
    sample_y=spec.lamp_y
    front=shell.nose(0,sample_y)
    shield_z=min(shell.hi[2]-.16,front-.26)
    underside=shell.hit(1,0,shield_z,-1)
    if underside is None: raise ValueError('Missing sump mount '+name)
    sy=max(.19,min(underside+.017,sample_y-.255))
    B('raid','alloy','sump',(0,sy,shield_z),(.90,.062,.42),.037,(-9,0,0))
    for side,tag in [(-1,'l'),(1,'r')]:
        x=side*.32
        ground=shell.hit(1,x,shield_z,-1)
        if ground is None: ground=underside
        strut('raid','graphite','sumprail'+tag,x,sy,shield_z-.07,max(sy+.035,ground+.025),shield_z-.14,.065,.09)

    # Utility lamps sit on short, visible body brackets with faces forward
    # of the donor grille. The Baja already carries its own roof light bar.
    lamp_x=(.375,.59) if name=='brass' else (.185,.48)
    if name!='outrider':
        mounts=[(side*x,shell.nose(side*x,sample_y)) for side in (-1,1) for x in lamp_x]
        bar_z=max(z for x,z in mounts)+.087
        B('raid','graphite','lampbar',(0,sample_y-.065,bar_z),(2*max(lamp_x)+.13,.052,.059),.017)
        for i,(x,z) in enumerate(mounts):
            B('raid','graphite','lampstay'+str(i),(x,sample_y-.053,(z+bar_z)/2),
              (.065,.055,bar_z-z+.041),.010)
            C('raid','graphite','case'+str(i),(x,sample_y+.031,bar_z+.053),.101,.113,'z')
            C('raid','lamp','lens'+str(i),(x,sample_y+.031,bar_z+.118),.081,.015,'z')
    # Splitters and skirts attach only to performance bodies. Commercial and
    # off-road machines keep high bumpers and gain rear carriers/roof hardware.
    if spec.rear=='wing':
        for n,kit in [(1,'sport'),(2,'works')]:
            z=front-.025
            y=max(.19,min(sy+.072,.38))
            B(kit,'graphite','chin',(0,y,z),(1.54+.12*n,.055,.19+.035*n),.032)
            for side,tag in [(-1,'l'),(1,'r')]:
                x=side*.57
                foot=shell.hit(1,x,z-.09,-1)
                if foot is None: foot=shell.hit(1,x,shield_z,-1)
                if foot is not None:
                    strut(kit,'graphite','chinpost'+tag,x,y,z-.045,max(y+.025,foot+.025),z-.11,.085,.12)
                if n==2:
                    lower=.57 if name not in ('solstice','vector') else .40
                    # Locate each canard against its own flank, outside the tire bay.
                    at_z=front-.24
                    wall=shell.hit(0,lower,at_z,side)
                    if wall is not None:
                        B(kit,'graphite','canard'+tag,(wall+side*.037,lower,at_z),(.14,.042,.25),.013,(7,0,side*7))
    return '\n'.join(code)
