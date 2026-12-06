# lcmap.py OBJ: print "label<TAB>string" for local .LC/.LANCHOR symbols pointing into string sections
import sys,subprocess,re
tc=__import__('os').path.expanduser('~/QtSDK/Madde/toolchains/arm-2009q3-67-arm-none-linux-gnueabi-x86_64-unknown-linux-gnu/arm-2009q3-67/bin/arm-none-linux-gnueabi-')
o=sys.argv[1]
secs={}
for l in subprocess.run([tc+'readelf','-SW',o],capture_output=True,text=True).stdout.splitlines():
    m=re.match(r'\s*\[\s*(\d+)\]\s+(\S+)\s+\S+\s+\S+\s+([0-9a-f]+)\s+([0-9a-f]+)',l)
    if m: secs[int(m.group(1))]=(m.group(2),int(m.group(3),16),int(m.group(4),16))
data=open(o,'rb').read()
for l in subprocess.run([tc+'readelf','-sW',o],capture_output=True,text=True).stdout.splitlines():
    f=l.split()
    if len(f)>=8 and (f[7].startswith('.LC') or f[7].startswith('.LANCHOR')) and f[6].isdigit():
        name,off,size=secs[int(f[6])]
        if 'rodata' not in name: continue
        p=off+int(f[1],16); e=data.find(b'\0',p)
        s=data[p:e].decode('latin1')
        if s and all(32<=ord(c)<127 for c in s): print(f[7]+'\t'+s)
