#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mount.h>
#include <sys/syscall.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <linux/fs.h>
#include <dirent.h>
#include <sys/sysmacros.h>
static void stop(const char *msg){
 dprintf(1,"R3S STOP %s errno=%d\n",msg,errno);for(;;)pause();
}
static int readfile(const char *p,char *b,int n){
 int f=open(p,O_RDONLY);if(f<0)return -1;
 int z=read(f,b,n-1);close(f);
 if(z<0)return -1;
 b[z]=0;b[strcspn(b,"\r\n")]=0;return z;
}
static void show(const char *p){
 char b[512];if(readfile(p,b,sizeof b)>0)dprintf(1,"R3S %s %s\n",p,b);
}
static void devices(int guard){
 char p[256];struct dirent *e;
 DIR *d=opendir("/s/block");if(!d)stop("block sysfs");
 while((e=readdir(d))){
 if(e->d_name[0]=='.'||!strncmp(e->d_name,"loop",4))continue;
 dprintf(1,"R3S block %s\n",e->d_name);
 if(guard)stop("unexpected storage");
 snprintf(p,sizeof p,"/s/block/%.60s/size",e->d_name);show(p);
 }closedir(d);
 d=opendir("/s/class/net");if(!d)stop("net sysfs");
 while((e=readdir(d))){
 if(e->d_name[0]=='.')continue;
 snprintf(p,sizeof p,"/s/class/net/%.60s/address",e->d_name);show(p);
 }closedir(d);
}
static void load(const char *name,const char *opts){
 int f=open(name,O_RDONLY);
 if(f<0||syscall(SYS_finit_module,f,opts,0))dprintf(1,"R3S load %s error %d\n",name,errno);
 else dprintf(1,"R3S loaded %s\n",name);
 if(f>=0)close(f);
}
static void nics(int virt){
 if(virt){load("/failover.ko","");load("/net_failover.ko","");load("/virtio_net.ko","");}
 else{load("/dwmac-rk.ko","");load("/r8169.ko","");}
}
static void full(int fd,void *b,int n,int write_mode){
 while(n){int r=write_mode?write(fd,b,n):read(fd,b,n);if(r<=0)stop("image I/O");n-=r;b=(char*)b+r;}
}
static void ramdisk(void){
 char b[256];unsigned major_n,minor_n;unsigned long long bytes=0;
 int src=open("/disk.sparse",O_RDONLY);if(src<0)stop("disk.sparse");
 load("/scsi_debug.ko","dev_size_mb=512 delay=0");
 for(int i=0;i<150&&access("/s/block/sda/device/model",R_OK);i++)usleep(100000);
 if(readfile("/s/block/sda/device/model",b,sizeof b)<0||strncmp(b,"scsi_debug",10))stop("not scsi_debug");
 int n=readlink("/s/block/sda",b,sizeof b-1);if(n<1)stop("sda path");b[n]=0;
 dprintf(1,"R3S RAM backend %s\n",b);
 if(!strstr(b,"/pseudo_0/")||!strstr(b,"/block/sda"))stop("not pseudo disk");
 if(readfile("/s/block/sda/dev",b,sizeof b)<0||sscanf(b,"%u:%u",&major_n,&minor_n)!=2)stop("sda dev");
 if(mknod("/ramtarget",S_IFBLK|0600,makedev(major_n,minor_n)))stop("mknod");
 int fd=open("/ramtarget",O_RDWR|O_EXCL);if(fd<0)stop("open RAM");
 if(ioctl(fd,BLKGETSIZE64,&bytes)||bytes!=536870912)stop("size");
 static char data[65536];
 unsigned index,last=0;
 for(;;){
 full(src,&index,4,0);if(index==0xffffffff)break;
 if(index>=8192||index<last)stop("chunk index");
 last=index+1;full(src,data,sizeof data,0);
 if(lseek(fd,(off_t)index*sizeof data,SEEK_SET)<0)stop("seek");
 full(fd,data,sizeof data,1);
 }
 if(fsync(fd)||ioctl(fd,BLKRRPART))stop("partition scan");
 close(fd);close(src);unlink("/ramtarget");unlink("/disk.sparse");
 if(access("/s/block/sda/sda2",F_OK))stop("no system partition");
 dprintf(1,"R3S RAM disk ready\n");
}
int main(void){
 char b[512]={0};mkdir("/s",0755);mkdir("/p",0755);
 if(mount("sysfs","/s","sysfs",0,NULL)||mount("proc","/p","proc",0,NULL))stop("mount");
 readfile("/p/cmdline",b,sizeof b);int virt=strstr(b,"r3s_qemu=1")!=NULL;
 if(virt)load("/sdtest.ko","");
 else if(readfile("/s/firmware/devicetree/base/compatible",b,sizeof b)<0||strcmp(b,"friendlyarm,nanopi-r3s"))stop("wrong DT");
 for(int i=0;i<120&&access("/s/block/mmcblk0/mmcblk0p2/start",R_OK);i++)usleep(100000);
 show("/s/block/mmcblk0/device/type");
 if(!virt&&(readfile("/s/block/mmcblk0/device/type",b,sizeof b)<0||strcmp(b,"MMC")))stop("not eMMC");
 if(readfile("/s/block/mmcblk0/mmcblk0p2/start",b,sizeof b)<0||strcmp(b,"327680"))stop("unexpected layout");

 unsigned ma,mi;
 if(readfile("/s/block/mmcblk0/mmcblk0p2/dev",b,sizeof b)<0||sscanf(b,"%u:%u",&ma,&mi)!=2||mknod("/data",S_IFBLK|0600,makedev(ma,mi)))stop("eMMC node");
 mkdir("/persist",0700);
 if(mount("/data","/persist","ext4",MS_NOATIME|MS_NODEV|MS_NOSUID,"errors=remount-ro")||access("/persist/.r3s-data",F_OK))stop("persistent data");
 ramdisk();
 if(umount("/s")||umount("/p"))stop("umount");
 mkdir("/eproc",0700);
 if(mount("proc","/eproc","proc",0,NULL))stop("proc");
 int child=fork();if(child<0)stop("fork");
 if(!child){
 for(int i=0;i<20000;i++){
 if(!mount("/persist/rw","/eproc/1/root/flash/rw",NULL,MS_BIND,NULL)||!mount("/persist/rw","/eproc/1/root/system/flash/rw",NULL,MS_BIND,NULL)){
 dprintf(1,"R3S persistent rw mounted\n");sleep(32);nics(virt);_exit(0);
 }
 usleep(1000);
 }
 show("/eproc/1/mounts");stop("bind");
 }
 execl("/init","/init",NULL);stop("exec");
}
