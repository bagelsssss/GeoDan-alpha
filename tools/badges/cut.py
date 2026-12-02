import numpy as np
from PIL import Image
from scipy import ndimage as ndi
A='/mnt/user-data/attachments/1722ac5a-53ab-538e-b5e0-0634b7cd5b7b/'
sheet=np.array(Image.open(A+'d2fbe0e1-image.png').convert('RGB')).astype(float)
BG=np.array([43,34,39],float)
NAMES=['1','2','3','4','5','6','7','8','9','10','alpha','beta','gamma','delta','epsilon','zeta','eta','theta','iota','kappa']
def cut(cell):
    d=np.abs(cell-BG).sum(2)
    solid=d>60
    # nearest solid pixel colour for every pixel
    idx=ndi.distance_transform_edt(~solid,return_distances=False,return_indices=True)
    F=cell[idx[0],idx[1]]
    v=F-BG
    num=((cell-BG)*v).sum(2); den=(v*v).sum(2)+1e-6
    a=np.clip(num/den,0,1)
    a[solid]=1
    a[d<3]=0
    out=np.dstack([F,a*255]).clip(0,255).astype(np.uint8)
    ys,xs=np.where(a>0.02)
    pad=4
    y0,y1,x0,x1=max(ys.min()-pad,0),ys.max()+pad+1,max(xs.min()-pad,0),xs.max()+pad+1
    return out[y0:y1,x0:x1]
import os
os.makedirs('base',exist_ok=True)
for i,n in enumerate(NAMES):
    r,c=divmod(i,5)
    cell=sheet[r*250:(r+1)*250,c*250:(c+1)*250]
    o=cut(cell)
    Image.fromarray(o,'RGBA').save(f'base/{i+1:02d}_{n}.png')
    print(n,o.shape[:2])
