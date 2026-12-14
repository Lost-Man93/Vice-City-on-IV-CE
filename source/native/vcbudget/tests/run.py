"""Runs plugin_test.exe. When asked, writes a copy of its Linux memory list with one 64 MiB driver mapping added."""
import subprocess,os,sys,shutil
p=subprocess.Popen(['wine','plugin_test.exe'],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.DEVNULL,text=True,bufsize=1)
for line in p.stdout:
    print(line,end='',flush=True)
    if line.startswith('MAP '):
        at=int(line.split()[1])
        pid=next(d for d in os.listdir('/proc') if d.isdigit() and open(f'/proc/{d}/cmdline','rb').read().split(b'\0')[0].endswith(b'plugin_test.exe'))
        lines=open(f'/proc/{pid}/maps').read().splitlines(); out=[]
        for l in lines:
            a,b=(int(x,16) for x in l.split()[0].split('-')); rest=l.split(' ',1)[1]
            if a<=at and at+(64<<20)<=b:
                assert rest.startswith('---p'),l
                out+=[f'{a:08x}-{at:08x} {rest}']*(a<at)+[f'{at:08x}-{at+(64<<20):08x} rw-s 00000000 00:06 900 /dev/dri/renderD128',f'{at+(64<<20):08x}-{b:08x} {rest}']
            else: out.append(l)
        os.makedirs(f'proc/{pid}',exist_ok=True); open(f'proc/{pid}/maps','w').write('\n'.join(out)+'\n')
        p.stdin.write('go\n'); p.stdin.flush()
shutil.rmtree('proc',ignore_errors=True)
sys.exit(p.wait())
