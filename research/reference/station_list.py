"""Observe the installed list of shop offers once, after entering the world."""
import os
import struct
import time

from cockpit import Cockpit, CAMERA


def menu_stock(app,exe_hash):
    # The existing lab adapter admits only our own isolated king.exe child,
    # for a recognized edition at the original spawn. No arbitrary addresses.
    camera=Cockpit(app,exe_hash)
    try:
        index={0x6969d0:0x68cbe8,0x695930:0x68bb48}[CAMERA[exe_hash]]
        def observation():
            fd=camera.stream.fileno()
            first,end=struct.unpack("<II",os.pread(fd,8,index))
            if not (first and 0<end-first<=4*64 and (end-first)%4==0):
                raise ValueError("unexpected service count")
            result=[]
            for (record,) in struct.iter_unpack("<I",os.pread(fd,end-first,first)):
                shop,node,x,y,z=struct.unpack("<ii3d",os.pread(fd,32,record+328))
                items=struct.unpack("<"+"I12x"*19,os.pread(fd,19*16,record))
                if not (0<=node<2048 and 0<=shop<=65535 and all(abs(v)<100000 for v in (x,y,z))
                        and all(0<=a<=(3 if k==9 else 1) for k,a in enumerate(items))):
                    raise ValueError("invalid service offer")
                result.append(dict(id=shop,node=node,position=[round(v*1000) for v in (x,y,z)],
                                   offered=list(items)))
            if len(result)!=(end-first)//4:
                raise ValueError("incomplete service list")
            return result
        data=observation()
        time.sleep(.15)
        if data!=observation():
            raise ValueError("unstable service list")
        return dict(image=exe_hash,shops=data)
    finally:
        camera.stream.close()
