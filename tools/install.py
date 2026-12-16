import os, subprocess as sp, time
from pathlib import Path

def guest(kernel, log, steps, timeout=240, finish=False):
    with open(log,'wb',buffering=0) as f, sp.Popen(kernel,stdin=sp.PIPE,stdout=f,stderr=sp.STDOUT) as p:
        end=time.monotonic()+timeout
        try:
            for marker,answer in steps:
                while marker not in Path(log).read_bytes():
                    if p.poll() is not None or time.monotonic()>end:
                        raise RuntimeError(f"Missing {marker!r}, see {log}")
                    time.sleep(.25)
                    if marker==b'Password changed' and b'do not match' in Path(log).read_bytes() and answer is not None:
                        p.stdin.write(answer)
                        p.stdin.flush()
                        answer=None
                if answer and marker!=b'Password changed':
                    time.sleep(.8)
                    p.stdin.write(answer)
                    p.stdin.flush()
            if finish and p.wait(timeout=45):
                raise RuntimeError(log)
        finally:
            if p.poll() is None:
                p.terminate()
                p.wait(timeout=15)

def install():
    firmware=Path(os.environ.get('EFI_DIR','/usr/share/qemu-efi-aarch64'))/'QEMU_EFI.fd'
    with open('disk.raw','xb') as f:
        f.truncate(512<<20)
    cmd='qemu-system-aarch64 -machine virt -cpu cortex-a72 -m 1024 -nodefaults -display none -serial stdio -monitor none -nic none -no-reboot'.split()
    cmd+=['-bios',str(firmware),'-L',os.environ.get('QEMU_DIR','/usr/share/qemu')]
    cmd+='-drive if=none,id=os,file=disk.raw,format=raw -device nvme,drive=os,serial=FRBUILD001 -drive if=none,id=cd,file=input.iso,format=raw,media=cdrom,readonly=on -device virtio-scsi-pci -device scsi-cd,drive=cd,bootindex=1 -drive if=none,id=iso,file=input.iso,format=raw,readonly=on -device virtio-blk-pci,drive=iso'.split()
    guest(cmd,'install.log',[(b'Looking for harddrives',b'\r'),(b'Main package',b'i'),(b"'/dev/nvme0n1'",None),(b'Continue? [y/n]',b'y'),(b'Software installed.',b'\r')],finish=True)
if __name__=='__main__':
    install()
