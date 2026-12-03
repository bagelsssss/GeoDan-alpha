import numpy as np, scipy.ndimage as ndi, glob, os, json
from PIL import Image
SS=4
FILL_DEPTH={'01':12,'02':12,'03':12,'04':12,'05':12,'06':10,'07':10,'08':10,'09':10,'10':10,
            '11':10,'12':8,'13':10,'14':10,'15':10,'16':8,'17':8,'18':8,'19':8,'20':10}
MARK_GAP=5
def analyse(a,F):
    m=a[...,3]>127
    d=ndi.distance_transform_edt(m)
    ys,xs=np.nonzero(m&(d>=F+2)&(a[...,3]>240))
    cols=a[ys,xs,:3]
    coef=np.linalg.lstsq(np.c_[xs,ys,np.ones(len(xs))],cols,rcond=None)[0]
    G=coef[:2].T
    s=np.linalg.svd(G,compute_uv=False)
    u,s,vt=np.linalg.svd(G,full_matrices=False)
    dirv=vt[0] if s[0]>1e-3 else np.array([1,1])/np.sqrt(2)
    if dirv[0]+dirv[1]<0: dirv=-dirv
    t=xs*dirv[0]+ys*dirv[1]; lo,hi=np.percentile(t,2),np.percentile(t,98)
    nb=32; tn=np.clip((t-lo)/max(hi-lo,1e-6),0,1); ramp=[]
    for b in range(nb):
        sel=(tn>=b/nb)&(tn<=(b+1)/nb+1e-9)
        ramp.append(np.median(cols[sel],0) if sel.sum()>5 else (ramp[-1] if ramp else cols.mean(0)))
    ramp=np.array(ramp)
    # ring ratios: border pixel / local fill colour at the same gradient position
    yy,xx=np.mgrid[0:a.shape[0],0:a.shape[1]]
    tall=np.clip(((xx*dirv[0]+yy*dirv[1])-lo)/max(hi-lo,1e-6),0,1)
    loc=ramp[np.minimum((tall*nb).astype(int),nb-1)]
    ratio=[]
    for k in range(F):
        sel=m&(d>=k)&(d<k+1)&(a[...,3]>200)
        if sel.sum()<4: ratio.append(ratio[-1] if ratio else np.array([.1,.1,.1])); continue
        r=a[sel][:,:3]/np.maximum(loc[sel],8.)
        ratio.append(np.median(np.minimum(r,3.),0))
    return d,np.array(ratio),dirv,ramp
def rrect(w,h,cx,cy,r,W,H):
    yy,xx=np.mgrid[0:H,0:W]+0.5
    qx=np.abs(xx-cx)-(w/2-r); qy=np.abs(yy-cy)-(h/2-r)
    return (np.hypot(np.maximum(qx,0),np.maximum(qy,0))+np.minimum(np.maximum(qx,qy),0))<=r
def make_mark(kind,Hg,ratio,dirv,ramp,F,ring_fixed=None):
    T=0.085*Hg; L=0.25*Hg; PT=0.10*Hg; PL=0.31*Hg; PT=0.09*Hg if kind=='+' else PT; B=15.0; k=0.75 if kind=='+' else 1.0
    side=int(max(L,PL)+2*B)+10; side+=side%2
    Wc=side*SS; Hc=side*SS; cx=cy=Wc/2
    if kind=='-': core=rrect(L*SS,T*SS,cx,cy,T*SS*0.4,Wc,Hc)
    else: core=rrect(PL*SS,PT*SS,cx,cy,0,Wc,Hc)|rrect(PT*SS,PL*SS,cx,cy,0,Wc,Hc)
    outer=ndi.distance_transform_edt(~core)<=B*k*SS
    dO=ndi.distance_transform_edt(outer)/SS
    ys,xs=np.nonzero(core); tt=xs*dirv[0]+ys*dirv[1]; lo,hi=tt.min(),tt.max()
    yy,xx=np.mgrid[0:Hc,0:Wc]
    tn=np.clip(((xx*dirv[0]+yy*dirv[1])-lo)/max(hi-lo,1e-6),0,1)
    nb=len(ramp); loc=ramp[np.minimum((tn*nb).astype(int),nb-1)]
    def sm(x,e,w=1.5): return np.clip((x-(e*k-w/2))/w,0,1)[...,None]
    ringc=np.array(ring_fixed) if ring_fixed is not None else np.clip(loc*0.33,0,255)
    ringc=np.broadcast_to(ringc,loc.shape)
    col=np.array([14.,13.,14.])+0*loc
    col=col*(1-sm(dO,4))+np.array([27.,23.,23.])*sm(dO,4)
    col=col*(1-sm(dO,8))+ringc*sm(dO,8)
    col=col*(1-sm(dO,15))+loc*sm(dO,15)
    rgba=np.zeros((Hc,Wc,4)); rgba[...,:3]=np.clip(col,0,255); rgba[...,3]=outer*255.
    pm=rgba.copy(); pm[...,:3]*=pm[...,3:4]/255.
    pm=pm.reshape(Hc//SS,SS,Wc//SS,SS,4).mean((1,3))
    al=pm[...,3]; rgb=np.where(al[...,None]>0,pm[...,:3]/np.maximum(al[...,None],1e-6)*255.,0)
    img=Image.fromarray(np.clip(np.dstack([rgb,al]),0,255).astype(np.uint8),'RGBA')
    img=img.crop(img.getbbox()); al=np.array(img)[...,3].astype(float)
    pad=12; W2,H2=img.width+2*pad,img.height+2*pad
    sh=np.zeros((H2,W2)); sh[pad+4:pad+4+img.height,pad:pad+img.width]=al/255.
    sh=ndi.gaussian_filter(sh,4)*0.45
    base=np.zeros((H2,W2,4)); base[...,3]=sh*255
    comp=Image.fromarray(base.astype(np.uint8),'RGBA'); comp.alpha_composite(img,(pad,pad))
    return comp
out='assets/badges'; os.makedirs(out,exist_ok=True)
for f in glob.glob(out+'/[0-9]*.png'): os.remove(f)
manifest={}
for f in sorted(glob.glob('tools/badges/base/*.png')):
    nn,name=os.path.basename(f)[:-4].split('_',1); F=FILL_DEPTH[nn]
    base=Image.open(f).convert('RGBA'); a=np.array(base).astype(float)
    d,ratio,dirv,ramp=analyse(a,F); m=a[...,3]>127
    bb=base.getbbox(); Hg=bb[3]-bb[1]
    rf=(74,48,37) if int(nn)<=10 else None
    minus=make_mark('-',Hg,ratio,dirv,ramp,F,rf); plus=make_mark('+',Hg,ratio,dirv,ramp,F,rf)
    PAD=12
    mw=max(minus.width,plus.width)-2*PAD; mh=max(minus.height,plus.height)-2*PAD
    my0=max(int(bb[1]+0.25*Hg-mh/2),0)
    rows=np.nonzero(m[my0:my0+mh].any(1))[0]
    xr=int(max(np.nonzero(m[r+my0])[0].max() for r in rows))+1 if len(rows) else bb[2]
    x0=xr+2; CW=x0+2*mw+MARK_GAP+PAD+4; CH=base.height
    def canvas(marks):
        c=Image.new('RGBA',(CW,CH),(0,0,0,0)); c.alpha_composite(base,(0,0)); xc=x0
        for mk in marks:
            bw,bh=mk.width-2*PAD,mk.height-2*PAD
            c.alpha_composite(mk,(xc-PAD,my0+(mh-bh)//2-PAD)); xc+=bw+MARK_GAP
        return c
    for sfx,mk in {'mm':[minus,minus],'m':[minus],'':[],'p':[plus],'pp':[plus,plus]}.items():
        canvas(mk).save(f"{out}/{nn}_{name}{'_'+sfx if sfx else ''}.png")
    manifest[f"{nn}_{name}"]={'glyph_h':Hg,'canvas':[CW,CH]}
json.dump(manifest,open(out+'/manifest.json','w'),indent=1)
print(len(os.listdir(out)))
