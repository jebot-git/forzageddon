"""Forma-Pipe profiles for the pickup, hillclimb hatch and prototype."""
import math


def loft(name,sections,arches=False):
    """Loft transverse profiles along the longitudinal axis."""
    rings=[]
    for z,bottom,top,width,roof in sections:
        rings.append((z,[(-width*.94,bottom),(width*.94,bottom),(width,bottom+.085),
                         (width,top-.10),(roof,top),(-roof,top),(-width,top-.10),(-width,bottom+.085)]))
    code=f'{name} = loft({rings},segs=12)'
    if arches:
        for z in (-1.30,1.30):
            code+=f' | cut(cyl(0.479,3.0,segs=20,axis=x) | move(0,0.40,{z}))'
    return code


def build(name,box,cylinder):
    out=[]
    def B(material,tag,pos,size,r=.0,rot=None):
        out.append(box('common__'+material+'__'+tag,pos,size,r,rot))
    def C(material,tag,pos,radius,length,axis,segs):
        out.append(cylinder('common__'+material+'__'+tag,pos,radius,length,axis,segs))
    if name in ('breakwater','outrider'):
        baja=name=='outrider'
        h=.19 if baja else 0
        out.append(loft('common__paint__cabandhood',[
            (-.66,.35+h,.99+h,1.00,.97),(.70,.34+h,1.09+h,1.03,.96),
            (1.52,.32+h,1.02+h,1.02,.92),(2.20,.38+h,.91+h,.93,.87)],True))
        out.append(loft('common__glass__cabglass',[
            (-.63,.93+h,1.69+h,.87,.79),(-.38,.96+h,1.75+h,.94,.78),
            (.40,1.01+h,1.72+h,.94,.76),(.91,1.01+h,1.13+h,.88,.79)]))
        B('paint','roof',(0,1.747+h,-.01),(1.56,.075,.82),.055)
        B('graphite','bedliner',(0,.72+h,-1.47),(1.83,.11,1.61),.043)
        for side in (-1,1):
            tag='l' if side<0 else 'r'
            B('paint','cabpost'+tag,(side*.86,1.36+h,-.55),(.072,.73,.11),.014)
            B('paint','apillar'+tag,(side*.824,1.392+h,.63),(.079,.761,.075),.017,(-39,0,0))
            B('graphite','windowseal'+tag,(side*.935,1.073+h,.01),(.043,.050,1.02),.010)
            B('paint','sill'+tag,(side*.91,1.018+h,.03),(.085,.075,1.2),.016)
            B('graphite','handle'+tag,(side*1.013,.95+h,-.34),(.026,.046,.16),.009)
            # Raised rails preserve a recessed, open cargo bed.
            B('paint','bedside'+tag,(side*.917,.94+h,-1.45),(.16,.39,1.63),.042)
            B('graphite','railcap'+tag,(side*.918,1.15+h,-1.46),(.17,.032,1.64),.013)
            B('tail','stop'+tag,(side*.85,.95+h,-2.28),(.16,.22,.025),.014)
            B('lamp','head'+tag,(side*.68,.81+h,2.185),(.40,.15,.043),.022)
            if baja:
                B('graphite','cagestay'+tag,(side*.71,1.46+h,-1.11),(.092,1.10,.10),.018,(44,0,0))
                B('alloy','nerf'+tag,(side*1.02,.52,-.04),(.11,.095,1.55),.034)
        B('paint','tailgate',(0,.94+h,-2.25),(1.73,.40,.092),.038)
        B('graphite','grille',(0,.79+h,2.225),(.86,.20,.039),.022)
        B('alloy','bumper',(0,.52+h,2.21),(1.83,.105,.15),.041)
        B('alloy','rearbar',(0,.48+h,-2.26),(1.83,.12,.17),.044)
        for i in range(7):
            B('graphite','bedrib'+str(i),((i-3)*.22,.793+h,-1.49),(.053,.046,1.34),.012)
        if baja:
            B('graphite','cagecross',(0,1.85+h,-.68),(1.53,.10,.10),.022)
            C('rubber','spare',(0,.98+h,-1.64),.43,.20,'y',18)
            C('bronze','sparedish',(0,1.09+h,-1.64),.235,.035,'y',12)
            for i in range(5):
                x=(i-2)*.28
                C('graphite','lightcase'+str(i),(x,1.88+h,-.04),.115,.11,'z',12)
                C('lamp','light'+str(i),(x,1.88+h,.022),.093,.015,'z',12)
    elif name=='tundra':
        B('graphite','cabin',(0,.955,-.74),(1.60,.073,1.86),.045)
        for side in (-1,1):
            tag='l' if side<0 else 'r'
            B('rubber','cushion'+tag,(side*.431,1.10,-.14),(.60,.17,.55),.060)
            B('graphite','seatback'+tag,(side*.431,1.40,-.44),(.57,.61,.12),.046,(8,0,0))
            B('rubber','headrest'+tag,(side*.431,1.71,-.48),(.34,.17,.135),.043)
            B('graphite','rollpost'+tag,(side*.842,1.66,-.714),(.065,.61,.073),.017)
        B('graphite','rollcross',(0,1.965,-.714),(1.74,.073,.073),.018)
        B('rubber','rearbench',(0,1.14,-1.34),(1.40,.17,.51),.052)
        B('graphite','backrest',(0,1.36,-1.61),(1.40,.43,.13),.044)
    elif name=='switchback':
        for side in (-1,1):
            tag='l' if side<0 else 'r'
            for i,z in enumerate((-1.30,1.30)):
                # Annular, faceted fender lip. Remove the lower half below the hub.
                x=side*1.028
                ring=f'cyl(0.52,0.205,segs=22,axis=x) | cut(cyl(0.419,0.35,segs=22,axis=x))'
                ring+=f' | cut(box(0.5,1.10,1.3) | move(0,-0.551,0)) | move({x},0.389,{z})'
                out.append(f'common__paint__arch{tag}{i} = '+ring)
            B('graphite','diveplane'+tag,(side*1.03,.51,1.84),(.28,.044,.46),.022,(10,0,side*8))
            B('graphite','wingplate'+tag,(side*1.10,1.74,-1.95),(.058,.30,.53),.025)
            B('graphite','wingleg'+tag,(side*.59,1.49,-1.86),(.074,.41,.13),.016,(-16,0,0))
        B('graphite','fixedracewing',(0,1.735,-1.94),(2.22,.073,.43),.031,(9,0,0))
        B('graphite','splitter',(0,.245,1.99),(2.18,.068,.40),.06)
        B('graphite','roofduct',(0,1.52,.03),(.59,.155,.67),.076)
    elif name=='vector':
        out.append(loft('common__paint__dorsal',[
            (-2.32,.22,.58,.91,.72),(-1.51,.22,.79,1.04,.91),(-.42,.19,.59,.93,.69),
            (.58,.20,.52,.79,.51),(1.50,.19,.50,.70,.42),(2.37,.19,.34,.64,.32)],True))
        out.append(loft('common__glass__bubble',[
            (-1.13,.53,.73,.55,.39),(-.62,.55,1.19,.67,.40),(-.19,.52,1.25,.67,.44),
            (.42,.49,1.11,.63,.40),(.98,.44,.60,.53,.37)]))
        out.append(loft('common__paint__nosebridge',[
            (.40,.36,.78,.62,.47),(.92,.31,.71,.64,.56),(1.39,.24,.63,.66,.54),
            (1.86,.22,.52,.70,.57),(2.36,.19,.34,.64,.38)]))
        for side in (-1,1):
            # Real prototypes enclose the inboard face of the wheel tub.
            B('paint',f'innerfender{int(side>0)}',(side*.587,.61,1.32),(.074,.41,.74),.036)
        B('paint','cockpitroof',(0,1.215,-.33),(.71,.078,.49),.050)
        for side in (-1,1):
            tag='l' if side<0 else 'r'
            fender=loft('common__paint__pod'+tag,[
                (-2.31,.24,.63,.32,.24),(-1.31,.23,.91,.34,.24),(-.29,.21,.53,.31,.22),
                (.80,.21,.72,.24,.17),(1.38,.22,.88,.31,.20),(2.26,.20,.47,.27,.15)])
            fender+=f' | move({side*.855},0,0)'
            for z in (-1.30,1.30):
                fender+=f' | cut(cyl(0.441,3.0,segs=20,axis=x) | move(0,0.39,{z}))'
            out.append(fender)
            B('lamp','led'+tag,(side*.855,.50,2.18),(.37,.040,.16),.018,(17,0,0))
            B('tail','taillamp'+tag,(side*.85,.546,-2.31),(.49,.055,.024),.014)
            B('graphite','sideduct'+tag,(side*.95,.52,-.15),(.47,.088,.61),.038)
            B('graphite','pylon'+tag,(side*.47,.88,-1.94),(.055,.60,.17),.016,(-21,0,0))
            for j in range(4):
                B('graphite',f'louvre{tag}{j}',(side*.86,.845,1.24+j*.075),(.32,.021,.029))
        B('graphite','fullfoil',(0,1.11,-2.11),(2.31,.060,.40),.027,(7,0,0))
        B('graphite','frontfloor',(0,.192,2.04),(2.12,.062,.61),.044)
        B('paint','sharkfin',(0,.89,-1.21),(.059,.51,.78),.018,(-15,0,0))
    return '\n'.join(out)
