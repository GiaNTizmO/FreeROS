from pathlib import Path as P
import gzip, hashlib, lzma, struct, subprocess as sp, shutil
BOARD=P(__file__).resolve().parents[1]/'boards/nanopi-r3s'
K=P('../linux-source-6.1').resolve()

def run(*args):
    sp.run(args,check=True)

def pack():
    stream=P('input.iso').read_bytes()[60675664:]
    init=lzma.LZMADecompressor().decompress(stream[:27631]+stream[27636:60404]+stream[60409:],max_length=174081)
    if hashlib.sha256(init).hexdigest()!='399ee8784665a2f8aa27665ae54ade39033ac3c713209d6b78911192ef67351e':
        raise ValueError('Unexpected RouterOS initramfs')
    run('aarch64-linux-gnu-gcc','-static','-Os','-s',BOARD/'init.c','-o','r3s')
    P('testmod').mkdir()
    shutil.copy(BOARD/'sdtest.c','testmod')
    P('testmod/Makefile').write_text('obj-m := sdtest.o\nccflags-y := -I$(srctree)/drivers/mmc/host\n')
    run('make','-C',K,'ARCH=arm64','CROSS_COMPILE=aarch64-linux-gnu-','M='+str(P('testmod').absolute()),'modules')
    with open('disk.raw','rb') as f,open('disk.sparse','wb') as out:
        for i in range(8192):
            b=f.read(65536)
            if len(b)!=65536: raise ValueError('short disk')
            if b.strip(b'\0'):out.write(struct.pack('<I',i)+b)
        out.write(b'\xff'*4)
    P('boot/extlinux').mkdir(parents=True)
    shutil.copy(K/'arch/arm64/boot/Image','boot')
    shutil.copy(K/'board.dtb','boot/emmc.dtb')
    dt='boot/emmc.dtb'
    for node in sp.check_output(['fdtget','-l',dt,'/'],text=True).split():
        if node.startswith('usb@') or node=='mmc@fe2b0000':
            run('fdtput','-t','s',dt,'/'+node,'status','disabled')
    shutil.copy(BOARD/'extlinux.conf','boot/extlinux')
    modules={p.name:p for p in K.rglob('*.ko')}
    for test in (False,True):
        names=[P('r3s'),P('disk.sparse'),modules['scsi_debug.ko'],modules['dwmac-rk.ko'],modules['r8169.ko']]
        if test:
            names.extend([modules[n+'.ko'] for n in ('failover','net_failover','virtio_net')])
            names.append(P('testmod/sdtest.ko'))
        data=bytearray()
        for i,p in enumerate(names+[None]):
            name=p.name if p else 'TRAILER!!!'
            b=p.read_bytes() if p else b''
            fields=[i+40,0o100755 if name=='r3s' else 0o100644,0,0,1,0,len(b),0,0,0,0,len(name)+1,0]
            data.extend(('070701'+''.join('%08x'%x for x in fields)+name+'\0').encode())
            data.extend(bytes(-len(data)%4));data.extend(b);data.extend(bytes(-len(data)%4))
        P('test.gz' if test else 'boot/ros.gz').write_bytes(gzip.compress(init+data,compresslevel=2,mtime=0))
    with gzip.open('openwrt.gz') as f:
        prefix=bytearray(f.read(32<<20))
    if prefix[510:512]!=b'\x55\xaa' or b'friendlyarm,nanopi-r3s' not in prefix:
        raise ValueError('Wrong bootloader')
    def part(active,kind,start,size):
        return struct.pack('<B3sB3sII',active,b'\xfe\xff\xff',kind,b'\xfe\xff\xff',start,size)
    prefix[446:510]=part(128,12,65536,262144)+part(0,218,327680,974848)+bytes(32)
    P('mbr').write_bytes(prefix)

if __name__=='__main__':pack()
