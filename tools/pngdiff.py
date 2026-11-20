# Compares two PNG files pixel by pixel without PIL: python tools/pngdiff.py a.png b.png
import sys, zlib, struct
def load(p):
    d=open(p,'rb').read(); i=8; idat=b''
    while i<len(d):
        n,t=struct.unpack('>I4s',d[i:i+8]); c=d[i+8:i+8+n]; i+=12+n
        if t==b'IHDR': w,h,bd,ct=struct.unpack('>IIBB',c[:10])
        elif t==b'IDAT': idat+=c
    bpp={2:3,6:4,0:1,4:2}[ct]; raw=zlib.decompress(idat); st=w*bpp; out=bytearray(); prev=bytearray(st); o=0
    for y in range(h):
        f=raw[o]; line=bytearray(raw[o+1:o+1+st]); o+=1+st
        for x in range(st):
            a=line[x-bpp] if x>=bpp else 0; b=prev[x]; c=prev[x-bpp] if x>=bpp else 0
            if f==1: line[x]=(line[x]+a)&255
            elif f==2: line[x]=(line[x]+b)&255
            elif f==3: line[x]=(line[x]+(a+b)//2)&255
            elif f==4:
                pp=a+b-c; pa,pb,pc=abs(pp-a),abs(pp-b),abs(pp-c)
                line[x]=(line[x]+(a if pa<=pb and pa<=pc else b if pb<=pc else c))&255
        out+=line; prev=line
    return w,h,bpp,out
w,h,bpp,a=load(sys.argv[1]); _,_,_,b=load(sys.argv[2])
n=0; xs=[];ys=[]
for i in range(w*h):
    if a[i*bpp:i*bpp+bpp]!=b[i*bpp:i*bpp+bpp]: n+=1; xs.append(i%w); ys.append(i//w)
print(sys.argv[2].split('/')[-1], f'{w}x{h}', 'diff', n, (min(xs),min(ys),max(xs),max(ys)) if n else '')
