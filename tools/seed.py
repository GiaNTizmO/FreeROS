from install import guest
from pathlib import Path
import ipaddress, os, secrets, sys

def seed(address):
    ip=ipaddress.IPv6Address(address)
    if not ip.is_link_local or ip.scope_id:
        raise ValueError('Expected link-local IPv6 without interface suffix')
    secret='Fr!'+secrets.token_hex(16)
    Path('password.txt').write_text(secret+'\n')
    cmd='qemu-system-aarch64 -machine virt -cpu cortex-a72 -m 2048 -nodefaults -display none -serial stdio -monitor none -nic none -no-reboot -kernel boot/Image -initrd test.gz -device sdhci-pci -drive file=test.img,if=none,id=sd,format=raw -device sd-card,drive=sd'.split()
    cmd+=['-L',os.environ.get('QEMU_DIR','/usr/share/qemu'),'-append','console=ttyAMA0 loglevel=6 r3s_qemu=1 rdinit=/r3s ros_compat.enable=1 nexthop.ros_direct=1 panic=1']
    acl=f'192.168.88.0/24,{ip}/128'
    guest(cmd,'seed.log',[
        (b'Login:',b'admin+ct\r'),(b'Password:',b'\r'),(b'software license?',b'n\r'),
        (b'to continue!',b'\r'),(b'new password>',secret.encode()+b'\r'),
        (b'repeat new password>',secret.encode()+b'\r'),
        (b'Password changed',secret.encode()+b'\r'),(b'loaded /virtio_net.ko',b'/system identity set name=NanoPi-R3S\r'),
        (b'[admin@NanoPi-R3S]',b'/ip service disable [find where dynamic=no and name!="winbox"]\r'),
        (b'dynamic=no',f'/ip service set winbox disabled=no address={acl}\r'.encode()),
        (b'address=192.168',b'/ip service print detail without-paging where name=winbox\r'),
        (('available-from='+acl).encode(),b'/system reboot\r'),(b'[y/N]',b'y\r')],finish=True)
    if b'R3S persistent rw mounted' not in Path('seed.log').read_bytes():
        raise RuntimeError('No persistent storage')
if __name__=='__main__':seed(sys.argv[1])
