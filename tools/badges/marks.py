import numpy as np, scipy.ndimage as ndi, glob, os, json
from PIL import Image
SS=4
FILL_DEPTH={'01':12,'02':12,'03':12,'04':12,'05':12,'06':10,'07':10,'08':10,'09':10,'10':10,
            '11':10,'12':8,'13':10,'14':10,'15':10,'16':8,'17':8,'18':8,'19':8,'20':10}
def analyse(a, F):
    m=a[...,3]>127
    d=ndi.distance_transform_edt(m)
    prof=[]
    for k in range(F):
        sel=m&(d>=k)&(d<k+1)
        prof.append(np.median(a[sel][:,:3],0) if sel.sum()>3 else (prof[-1] if prof else np.array([18,16,16.])))
    prof=np.array(prof)
    ys,xs=np.nonzero(m&(d>=F+2)&(a[...,3]>240))
    cols=a[ys,xs,:3]
    A=np.c_[xs,ys,np.ones(len(xs))]
    coef,_,_,_=np.linalg.lstsq(A,cols,rcond=None)       # 3x3: rows x,y,1 ; cols rgb
    G=coef[:2].T                                          # 3x2
    u,s,vt=np.linalg.svd(G,full_matrices=False)
    dirv=vt[0]
    if s[0]<1e-3: dirv=np.array([1.,1.])/np.sqrt(2)
    # orient so t grows from top-left to bottom-right-ish
    if dirv[0]+dirv[1]<0: dirv=-dirv
    t=xs*dirv[0]+ys*dirv[1]
    lo,hi=np.percentile(t,2),np.percentile(t,98)
    tn=np.clip((t-lo)/max(hi-lo,1e-6),0,1)
    nb=32; ramp=[]
    for b in range(nb):
        sel=(tn>=b/nb)&(tn<=(b+1)/nb+1e-9)
        ramp.append(np.median(cols[sel],0) if sel.sum()>5 else (ramp[-1] if ramp else cols.mean(0)))
    return m,d,prof,dirv,np.array(ramp)
def pill(w,h,cx,cy,W,H,horizontal=True):
    yy,xx=np.mgrid[0:H,0:W]+0.5
    r=min(w,h)/2
    # distance to segment capsule
    if w>=h:
        half=(w-h)/2; px=np.clip(xx,cx-half,cx+half); dist=np.hypot(xx-px,yy-cy)
    else:
        half=(h-w)/2; py=np.clip(yy,cy-half,cy+half); dist=np.hypot(xx-cx,yy-py)
    return dist<=r
def make_mark(kind,Hg,prof,dirv,ramp,F):
    L=0.25*Hg; T=0.10*Hg; B=max(2.5,F*0.5)
    Wc=(int(L+2*B)+8)*SS; Hc=Wc
    cx,cy=Wc/2,Hc/2
    if kind=='-':
        core=pill(L*SS,T*SS,cx,cy,Wc,Hc)
    else:
        arm=L*1.4; Tp=T*0.78
        core=pill(arm*SS,Tp*SS,cx,cy,Wc,Hc)|pill(Tp*SS,arm*SS,cx,cy,Wc,Hc)
    Ob=B*SS
    dist_out=ndi.distance_transform_edt(~core)
    outer=dist_out<=Ob
    dO=ndi.distance_transform_edt(outer)/SS               # distance to outside, px
    ys,xs=np.nonzero(core)
    t=(xs*dirv[0]+ys*dirv[1]); lo,hi=t.min(),t.max()
    yy,xx=np.mgrid[0:Hc,0:Wc]
    tn=np.clip(((xx*dirv[0]+yy*dirv[1])-lo)/max(hi-lo,1e-6),0,1)
    nb=len(ramp); rimg=ramp[np.minimum((tn*nb).astype(int),nb-1)]
    idx=np.clip((dO/B*F).astype(int),0,F-1)
    pimg=prof[idx]
    inring=(dO<B)
    col=np.where(inring[...,None],pimg,rimg)
    rgba=np.zeros((Hc,Wc,4)); rgba[...,:3]=col; rgba[...,3]=outer*255.
    # premultiplied downsample
    pm=rgba.copy(); pm[...,:3]*=pm[...,3:4]/255.
    pm=pm.reshape(Hc//SS,SS,Wc//SS,SS,4).mean((1,3)) if Hc%SS==0 and Wc%SS==0 else None
    a=pm[...,3]; rgb=np.where(a[...,None]>0,pm[...,:3]/np.maximum(a[...,None],1e-6)*255.,0)
    out=np.dstack([rgb,a]); 
    img=Image.fromarray(np.clip(out,0,255).astype(np.uint8),'RGBA')
    return img.crop(img.getbbox())
names={}
files=sorted(glob.glob('/tmp/claude-0/badges/base/*.png'))
manifest={}
for f in files:
    nn,name=os.path.basename(f)[:-4].split('_',1)
    F=FILL_DEPTH[nn]
    base=Image.open(f).convert('RGBA'); a=np.array(base).astype(float)
    m,d,prof,dirv,ramp=analyse(a,F)
    bb=base.getbbox(); Hg=bb[3]-bb[1]
    minus=make_mark('-',Hg,prof,dirv,ramp,F); plus=make_mark('+',Hg,prof,dirv,ramp,F)
    gap=int(0.03*Hg)
    # canvas: base at left, room for two marks
    mw=max(minus.width,plus.width); mh=max(minus.height,plus.height)
    top_pad=0
    # tuck: right edge of glyph inside the mark rows
    my0=int(bb[1]+0.04*Hg); my1=my0+mh
    rows=np.nonzero(m[my0:my1].any(1))[0]
    cols=[np.nonzero(m[r])[0].max() for r in rows+my0] if len(rows) else [bb[2]]
    xr=int(max(cols))+1
    x0=xr+gap
    g2=int(0.07*Hg); CW=x0+2*mw+g2+4; CH=base.height
    def canvas(marks):
        c=Image.new('RGBA',(CW,CH),(0,0,0,0)); c.alpha_composite(base,(0,0))
        for i,mk in enumerate(marks):
            c.alpha_composite(mk,(x0+i*(mw+g2),my0+(mh-mk.height)//2))
        return c
    V={'mm':[minus,minus],'m':[minus],'':[],'p':[plus],'pp':[plus,plus]}
    manifest[f"{nn}_{name}"]={'glyph_h':Hg,'canvas':[CW,CH]}
    for sfx,mk in V.items():
        c=canvas(mk)
        c.save(f"/tmp/claude-0/badges/out/{nn}_{name}{'_'+sfx if sfx else ''}.png")
json.dump(manifest,open('/tmp/claude-0/badges/out/manifest.json','w'),indent=1)
print(len(os.listdir('/tmp/claude-0/badges/out')))
