# Rebuilds a badge base from a hand-made reference image: keeps its shape and its exact colours,
# optionally thickens the stroke, and applies the same outline layers as the marks.
# usage (repo root): python3 -I tools/badges/gen_from_reference.py <reference.png> <out.png> <scale> <thicken> <min_max_channel>
#   delta: ... 14_delta.png 0.73 7 0     gamma: ... 13_gamma.png 0.8 3 120
import sys, numpy as np, scipy.ndimage as ndi
from PIL import Image
SS=4; B=12.0
REF,OUT,SCALE,THICKEN,MINCH=sys.argv[1],sys.argv[2],float(sys.argv[3]),float(sys.argv[4]),float(sys.argv[5])
ref=Image.open(REF).convert('RGBA'); a=np.array(ref).astype(float)
lum=a[...,:3].mean(2)
fill=(a[...,3]>200)&((lum>75) if MINCH==0 else (a[...,:3].max(2)>MINCH))
lab,n=ndi.label(fill); sizes=ndi.sum(fill,lab,range(1,n+1)); fill=np.isin(lab,[i+1 for i,s in enumerate(sizes) if s>200])
ys,xs=np.nonzero(fill); cols=a[ys,xs,:3]
coef=np.linalg.lstsq(np.c_[xs,ys,np.ones(len(xs))],cols,rcond=None)[0]
u,s,vt=np.linalg.svd(coef[:2].T,full_matrices=False); dirv=vt[0]
if dirv[0]+dirv[1]<0: dirv=-dirv
t=xs*dirv[0]+ys*dirv[1]; lo,hi=np.percentile(t,2),np.percentile(t,98); tn=np.clip((t-lo)/(hi-lo),0,1)
nb=32; ramp=np.array([np.median(cols[(tn>=b/nb)&(tn<=(b+1)/nb)],0) for b in range(nb)])
# core mask and colour field, scaled and supersampled
by0,by1=ys.min(),ys.max()+1; bx0,bx1=xs.min(),xs.max()+1
fc=fill[by0:by1,bx0:bx1]; rgbc=a[by0:by1,bx0:bx1,:3]
ii=ndi.distance_transform_edt(~fc,return_indices=True)[1]
rgbc=rgbc[ii[0],ii[1]]                       # every pixel takes its nearest fill colour
w,h=int(fc.shape[1]*SCALE*SS),int(fc.shape[0]*SCALE*SS)
from PIL import ImageFilter
core=np.array(Image.fromarray((fc*255).astype(np.uint8)).resize((w,h),Image.BICUBIC).filter(ImageFilter.GaussianBlur(SS*0.8)))>127
colimg=np.array(Image.fromarray(rgbc.astype(np.uint8)).resize((w,h),Image.BICUBIC)).astype(float)
pad=int((THICKEN+B+14)*SS)
C=np.pad(core,pad); colimg=np.pad(colimg,((pad,pad),(pad,pad),(0,0)),mode='edge')
ex=((-C.shape[0])%SS,(-C.shape[1])%SS)
C=np.pad(C,((0,ex[0]),(0,ex[1]))); colimg=np.pad(colimg,((0,ex[0]),(0,ex[1]),(0,0)),mode='edge')
S=ndi.distance_transform_edt(~C)<=THICKEN*SS
O=ndi.distance_transform_edt(~S)<=B*SS
dO=ndi.distance_transform_edt(O)/SS
idx=ndi.distance_transform_edt(~C,return_indices=True)[1]
Cf=C.astype(float); sg=3*SS
den=ndi.gaussian_filter(Cf,sg)
locs=np.dstack([ndi.gaussian_filter(colimg[...,c]*Cf,sg)/np.maximum(den,1e-4) for c in range(3)])
loc=locs   # smooth weighted blend of the reference colours (no seam at the core edge)
H,W=O.shape
def sm(x,e,wd=1.5): return np.clip((x-(e-wd/2))/wd,0,1)[...,None]
col=np.array([14.,13.,14.])+0*loc
col=col*(1-sm(dO,4))+np.array([27.,23.,23.])*sm(dO,4)
col=col*(1-sm(dO,7))+np.clip(loc*0.33,0,255)*sm(dO,7)
col=col*(1-sm(dO,B))+loc*sm(dO,B)
rgba=np.zeros((H,W,4)); rgba[...,:3]=np.clip(col,0,255); rgba[...,3]=O*255.
pm=rgba.copy(); pm[...,:3]*=pm[...,3:4]/255.
pm=pm.reshape(H//SS,SS,W//SS,SS,4).mean((1,3)); al=pm[...,3]
rgb=np.where(al[...,None]>0,pm[...,:3]/np.maximum(al[...,None],1e-6)*255.,0)
img=Image.fromarray(np.clip(np.dstack([rgb,al]),0,255).astype(np.uint8),'RGBA'); img=img.crop(img.getbbox())
p=16; al=np.array(img)[...,3]/255.
sh=np.zeros((img.height+2*p,img.width+2*p)); sh[p+4:p+4+img.height,p:p+img.width]=al
sh=ndi.gaussian_filter(sh,5)*0.5
base=np.zeros(sh.shape+(4,)); base[...,3]=sh*255
out=Image.fromarray(base.astype(np.uint8),'RGBA'); out.alpha_composite(img,(p,p)); out=out.crop(out.getbbox())
out.save(OUT); print(out.size)
