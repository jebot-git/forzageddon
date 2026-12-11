// Run with the unmodified @mapbox/martini 0.2.0 package.
const fs = require('node:fs');
const Martini = require('@mapbox/martini');
const tiles = fs.readFileSync(process.argv[2], 'utf8').trim().split('\n').map(JSON.parse);
const sampler = new Martini(65);
const condition = require('./martini-conditioned.cjs');
const conditioned = process.argv[3] === '--conditioned';

function interpolate(mesh, heights, side, ox, oz) {
    const result = new Float64Array(side * side).fill(NaN);
    const v = mesh.vertices, tri = mesh.triangles;
    for(let i=0;i<tri.length;i+=3) {
        const a=tri[i]*2,b=tri[i+1]*2,c=tri[i+2]*2;
        const ax=v[a],ay=v[a+1],bx=v[b],by=v[b+1],cx=v[c],cy=v[c+1];
        const denominator=(by-cy)*(ax-cx)+(cx-bx)*(ay-cy);
        for(let y=Math.max(0,Math.ceil(Math.min(ay,by,cy)-oz));y<side&&y+oz<=Math.max(ay,by,cy);++y) {
            for(let x=Math.max(0,Math.ceil(Math.min(ax,bx,cx)-ox));x<side&&x+ox<=Math.max(ax,bx,cx);++x) {
                const px=x+ox-cx,py=y+oz-cy;
                const u=((by-cy)*px+(cx-bx)*py)/denominator;
                const w=((cy-ay)*px+(ax-cx)*py)/denominator;
                if(Math.min(u,w,1-u-w)<-1e-8)continue;
                result[y*side+x]=u*heights[ay*65+ax]+w*heights[by*65+bx]+(1-u-w)*heights[cy*65+cx];
            }
        }
    }
    if(result.some(x=>!Number.isFinite(x)))throw Error('Missing triangle');
    return result;
}
for(const tolerance of [0,.25,1,4]) {
    const errors=[],holdout=[],raster=new Map();let triangles=0,seams=0,seamMax=0,nodeMax=0,worst=0,worstAt=[];
    for(const t of tiles) {
        const mesh=conditioned ? condition(sampler,t,tolerance,interpolate) :
            sampler.createTile(Float32Array.from(t.heights)).getMesh(tolerance);
        triangles+=mesh.triangles.length/3;
        const nodes=interpolate(mesh,t.heights,65,0,0);
        nodes.forEach((v,i)=>{nodeMax=Math.max(nodeMax,Math.abs(v-t.heights[i]));});
        raster.set(t.x+','+t.z,nodes);
        const values=interpolate(mesh,t.heights,64,.375,.625);
        if(t.holdout){
            interpolate(mesh,t.heights,64,.8125,.1875).forEach((v,i)=>holdout.push(Math.abs(v-t.holdout[i])));
        }
        values.forEach((v,i)=>{
            const err=Math.abs(v-t.reference[i]);errors.push(err);
            if(err>worst){worst=err;worstAt=[t.x*256+4*(i%64+.375),t.z*256+4*(Math.floor(i/64)+.625)];}
        });
    }
    for(const t of tiles) {
        const a=raster.get(t.x+','+t.z);
        for(const [x,z,north] of [[t.x+1,t.z,false],[t.x,t.z+1,true]]) {
            const b=raster.get(x+','+z);if(!b)continue;
            ++seams;
            for(let i=0;i<65;++i)seamMax=Math.max(seamMax,Math.abs(a[north?4160+i:65*i+64]-b[north?i:65*i]));
        }
    }
    errors.sort((a,b)=>a-b);
    holdout.sort((a,b)=>a-b);
    console.log(JSON.stringify({conditioned,holdoutCount:holdout.length,
        holdoutP95:holdout[Math.floor(holdout.length*.95)],holdoutMax:holdout.at(-1),tiles:tiles.length,probes:errors.length,tolerance,triangles,seams,seamMax,nodeMax,worstAt,
        p95:errors[Math.floor(errors.length*.95)],max:errors.at(-1)}));
}
