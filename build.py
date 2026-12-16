#!/usr/bin/env python3
"""Build a private image from one verified installer, without root."""
from pathlib import Path
import argparse, hashlib, ipaddress, os, shutil, subprocess as sp, tempfile

ROOT=Path(__file__).resolve().parent
ISO='fb6302805e046904ea0703ca25adf41121e18cf32adb09893bf27ffb1cf9d11c'
URL='https://download.mikrotik.com/routeros/7.24.8/mikrotik-7.24.8-arm64.iso'
DEB=('https://snapshot.debian.org/file/88a9623d7b92776fbdae70dba1510eeca618a7fa',
     '9305d1a151b8e83dcb88aa11361e7b9513f0c252bdf7f5647e4542762d99c094')
BOOT=('https://downloads.openwrt.org/releases/24.10.5/targets/rockchip/armv8/openwrt-24.10.5-rockchip-armv8-friendlyarm_nanopi-r3s-ext4-sysupgrade.img.gz',
      'b505efc5f9846c716ce35c7706d99caa4a158db21b5953bd4383577a0231d342')

def verify(path,expected):
    with path.open('rb') as f:
        digest=hashlib.file_digest(f,'sha256').hexdigest()
    if digest!=expected:
        raise ValueError(f'SHA256 mismatch for {path.name}. Got {digest}, expected {expected}')

def verify_iso(path):
    if not path.is_file() or path.stat().st_size!=74801152:
        raise ValueError('Wrong ISO size or missing file')
    verify(path,ISO)

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('iso',type=Path)
    parser.add_argument('--check',action='store_true')
    parser.add_argument('--client-ipv6')
    parser.add_argument('--jobs',type=int,default=4)
    parser.add_argument('--output',type=Path,default=Path.home()/'FreeROS-output')
    parser.add_argument('--cache',type=Path,default=Path.home()/'.cache/freeros')
    args=parser.parse_args()
    src=args.iso.resolve()
    try: verify_iso(src)
    except (OSError,ValueError) as e:
        parser.error(f'{e}\nOnly RouterOS 7.24.8 ARM64 is supported. Download {URL}')
    print('Verified RouterOS 7.24.8 ARM64',flush=True)
    if args.check:return
    try: ip=ipaddress.IPv6Address(args.client_ipv6 or '')
    except ValueError:parser.error('Provide --client-ipv6 fe80::... without %index')
    if not ip.is_link_local or ip.scope_id or args.jobs<1:parser.error('Invalid link-local IP or jobs')
    out=args.output.resolve()
    cache=args.cache.resolve()
    if out.exists() or any(p.is_relative_to(ROOT) for p in (out,cache)):
        parser.error('Choose a new output directory and cache outside the repository')
    if os.geteuid()==0:parser.error('Use a regular Linux account')
    os.umask(0o077)
    cache.mkdir(parents=True,exist_ok=True)
    def fetch(name,spec):
        target=cache/name
        url,digest=spec
        if not target.exists():
            with tempfile.NamedTemporaryFile(dir=cache,delete=False) as f:
                try:
                    sp.run(['curl','-fLsS','--proto','=https','--retry','3',url],stdout=f,check=True)
                    verify(Path(f.name),digest)
                    os.replace(f.name,target)
                finally:Path(f.name).unlink(missing_ok=True)
        verify(target,digest)
        return target
    with tempfile.TemporaryDirectory(prefix='freeros-') as tmp:
        base=Path(tmp)
        stage=base/'image'
        stage.mkdir()
        def step(*cmd):
            print('Running',*cmd,flush=True)
            sp.run(cmd,cwd=stage,check=True)
        shutil.copyfile(src,stage/'input.iso')
        verify_iso(stage/'input.iso')
        shutil.copyfile(fetch('openwrt.gz',BOOT),stage/'openwrt.gz')
        verify(stage/'openwrt.gz',BOOT[1])
        step('dpkg-deb','-x',fetch('linux.deb',DEB),base/'deb')
        step('tar','-xJf',base/'deb/usr/src/linux-source-6.1.tar.xz','-C',base)
        step('bash',ROOT/'boards/nanopi-r3s/kernel.sh',base/'linux-source-6.1',str(args.jobs))
        step('python3',ROOT/'tools/install.py')
        step('python3',ROOT/'tools/pack.py')
        step('bash',ROOT/'tools/image.sh',str(ip))
        out.mkdir(parents=True)
        for name in ['R3S-7.24.8.img','password.txt','SHA256SUMS']:
            shutil.copyfile(stage/name,out/name)
        print('Private build saved to',out)

if __name__=='__main__':main()
