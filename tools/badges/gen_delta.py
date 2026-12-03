# Rebuilds the delta base from a hand-made reference (thin stroke, prominent hook):
# thickens the stroke to the Pusab weight and applies the same outline layers as the marks.
# usage: python3 -I tools/badges/gen_delta.py <reference.png>   (run from the repo root)
import sys, numpy as np, scipy.ndimage as ndi
from PIL import Image
SS=4; THICKEN=7; SCALE=0.73; B=12.0
ref=Image.open(sys.argv[1]).convert('RGBA'); a=np.array(ref).astype(float)
lum=a[...,:3].mean(2)
fill=(a[...,3]>200)&(lum>75)
lab,n=ndi.label(fill); sizes=ndi.sum(fill,lab,range(1,n+1)); fill=np.isin(lab,[i+1 for i,s in enumerate(sizes) if s>200])
ys,xs=np.nonzero(fill); cols=a[ys,xs,:3]
coef=np.linalg.lstsq(np.c_[xs,ys,np.ones(len(xs))],cols,rcond=None)[0]
u,s,vt=np.linalg.svd(coef[:2].T,full_matrices=False); dirv=vt[0]
if dirv[0]+dirv[1]<0: dirv=-dirv
t=xs*dirv[0]+ys*dirv[1]; lo,hi=np.percentile(t,2),np.percentile(t,98); tn=np.clip((t-lo)/(hi-lo),0,1)
nb=32; ramp=np.array([np.median(cols[(tn>=b/nb)&(tn<=(b+1)/nb)],0) for b in range(nb)])
# core mask, scaled and supersampled
by0,by1=ys.min(),ys.max()+1; bx0,bx1=xs.min(),xs.max()+1
core=Image.fromarray((fill[by0:by1,bx0:bx1]*255).astype(np.uint8))
w,h=int(core.width*SCALE*SS),int(core.height*SCALE*SS)
core=np.array(core.resize((w,h),Image.BICUBIC).filter(__import__('PIL.ImageFilter',fromlist=['x']).GaussianBlur(SS*0.8)))>127
pad=int((THICKEN+B+14)*SS); C=np.pad(core,pad); C=np.pad(C,((0,(-C.shape[0])%SS),(0,(-C.shape[1])%SS)))
S=ndi.distance_transform_edt(~C)<=THICKEN*SS
O=ndi.distance_transform_edt(~S)<=B*SS
dO=ndi.distance_transform_edt(O)/SS
H,W=O.shape; yy,xx=np.mgrid[0:H,0:W]
sy,sx=np.nonzero(S); tt=sx*dirv[0]+sy*dirv[1]; l2,h2=np.percentile(tt,2),np.percentile(tt,98)
tn=np.clip(((xx*dirv[0]+yy*dirv[1])-l2)/(h2-l2),0,1); loc=ramp[np.minimum((tn*nb).astype(int),nb-1)]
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
out.save('tools/badges/base/14_delta.png'); print(out.size)
