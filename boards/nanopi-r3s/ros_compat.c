// Diagnostic probes only, disposable ARM64 QEMU guest
#include <linux/module.h>
#include <linux/fs.h>
#include <linux/device.h>
#include <linux/miscdevice.h>
#include <linux/mm.h>
#include <linux/hrtimer.h>
#include <linux/poll.h>
#include <linux/netlink.h>
#include <net/net_namespace.h>
#include <net/sock.h>
static struct sock *ports[3];
static void listener(int i,int p){
 struct netlink_kernel_cfg cfg={.groups=32};
 ports[i]=netlink_kernel_create(&init_net,p,&cfg);
 pr_warn("ros_compat: netlink %d %s\n",p,ports[i]?"registered":"unavailable");
}
static bool enable;
module_param(enable, bool, 0444);
static struct page *pg;
static struct hrtimer t;
static enum hrtimer_restart tick(struct hrtimer *h){
 WRITE_ONCE(*(u32*)page_address(pg),(u32)(ktime_get_boottime_ns()/10000000));
 hrtimer_forward_now(h,ms_to_ktime(10));return HRTIMER_RESTART;
}
static int mapclock(struct file *f,struct vm_area_struct *v){
 if(v->vm_end-v->vm_start!=PAGE_SIZE || v->vm_pgoff || (v->vm_flags&VM_WRITE))return -EINVAL;
 v->vm_flags &= ~VM_MAYWRITE;
 pr_warn_ratelimited("ros_compat: clock %s mapped",current->comm);pr_warn_once("ros_compat: clock mapped\n");
 return vm_insert_page(v,v->vm_start,pg);
}
static ssize_t note(struct file *f,const char __user *b,size_t n,loff_t *o){
 pr_warn_ratelimited("ros_compat: jiffies write %s offset=%lld size=%zu\n",current->comm,*o,n);
  if(*o==16 && n==120){
 static atomic_t published=ATOMIC_INIT(0);
 unsigned char buf[120],*base=page_address(pg);
 if(copy_from_user(buf,b,n))return -EFAULT;
 if(atomic_cmpxchg(&published,0,1))return -EBUSY;
 memcpy(base+17,buf+1,119);
 smp_store_release(base+16,buf[0]);
 *o+=1;
 pr_warn("ros_compat: original state published\n");
 return n;
 }
 return -EOPNOTSUPP;
}
/* Time is read via mmap. No supported ioctl changes the event
 * generation in this build. Never signal readable on a clock tick. */
static DECLARE_WAIT_QUEUE_HEAD(state_wait);
static __poll_t state_poll(struct file *file, poll_table *table)
{
 poll_wait(file,&state_wait,table);
 return 0;
}
static long cmd(struct file *f,unsigned int c,unsigned long a){
 pr_warn_ratelimited("ros_compat: jiffies ioctl %s\n",current->comm);
 return -ENOTTY;
}
static const struct file_operations clocks={.poll=state_poll,.write=note,.compat_ioctl=cmd,.unlocked_ioctl=cmd,.owner=THIS_MODULE,.mmap=mapclock,.llseek=default_llseek};
static struct miscdevice clk={.minor=MISC_DYNAMIC_MINOR,.name="jiffies",.fops=&clocks,.mode=0600};
#include <linux/vmalloc.h>
#include <linux/overflow.h>
struct ring {
 struct mutex lock;
 wait_queue_head_t wait;
 u64 first, end;
 size_t cap;
 char *data;
};
static struct ring rings[256];
static struct ring *chan(struct file *f){return &rings[iminor(file_inode(f))];}
static int begin(struct inode *i,struct file *f){
 struct ring *r=chan(f);
 mutex_lock(&r->lock);
 if(!r->data)r->data=vzalloc(r->cap);
 f->f_pos=r->first;
 mutex_unlock(&r->lock);
 return r->data?0:-ENOMEM;
}
static ssize_t putlog(struct file *f,const char __user *b,size_t n,loff_t *o){
 struct ring *r=chan(f);
 size_t keep,pos,chunk;
 char *tmp;
 if(!n)return 0;
 mutex_lock(&r->lock);
 keep=min(n,r->cap);
 tmp=memdup_user(b+n-keep,keep);
 if(IS_ERR(tmp)){mutex_unlock(&r->lock);return PTR_ERR(tmp);}
 pos=(r->end+n-keep)%r->cap;
 chunk=min(keep,r->cap-pos);
 memcpy(r->data+pos,tmp,chunk);
 memcpy(r->data,tmp+chunk,keep-chunk);
 kfree(tmp);
 r->end+=n;
 if(r->end-r->first>r->cap)r->first=r->end-r->cap;
 mutex_unlock(&r->lock);
 wake_up_interruptible(&r->wait);
 return n;
}
static ssize_t getlog(struct file *f,char __user *b,size_t n,loff_t *o){
 struct ring *r=chan(f);size_t pos,chunk;int err;
 if(!n)return 0;
 for(;;){
  if(mutex_lock_interruptible(&r->lock))return -ERESTARTSYS;
  if(*o<r->first)*o=r->first;
  if(*o<r->end)break;
  mutex_unlock(&r->lock);
  if(f->f_flags&O_NONBLOCK)return -EAGAIN;
  err=wait_event_interruptible(r->wait,READ_ONCE(r->end)>*o);
  if(err)return err;
 }
 n=min_t(size_t,n,r->end-*o);
 pos=*o%r->cap;chunk=min(n,r->cap-pos);
 if(copy_to_user(b,r->data+pos,chunk)||copy_to_user(b+chunk,r->data,n-chunk)){
  mutex_unlock(&r->lock);return -EFAULT;
 }
 *o+=n;mutex_unlock(&r->lock);return n;
}
static __poll_t ready(struct file *f,poll_table *p){
 struct ring *r=chan(f);
 poll_wait(f,&r->wait,p);
 return EPOLLOUT|EPOLLWRNORM|(READ_ONCE(r->end)>READ_ONCE(f->f_pos)?EPOLLIN|EPOLLRDNORM:0);
}
static loff_t seeklog(struct file *f,loff_t off,int whence){
 struct ring *r=chan(f);loff_t base,result;
 mutex_lock(&r->lock);
 switch(whence){
 case SEEK_SET:base=r->first;break;
 case SEEK_CUR:base=f->f_pos;break;
 case SEEK_END:base=r->end;break;
 default:mutex_unlock(&r->lock);return -EINVAL;
 }
 if(check_add_overflow(base,off,&result)||result<0)result=-EINVAL;
 else f->f_pos=result;
 mutex_unlock(&r->lock);return result;
}
static long resize_log(struct file *f,unsigned int c,unsigned long arg){
 struct ring *r=chan(f);char *p;size_t cap;u64 j;
 if(c!=19457)return -ENOTTY;
 if(!arg||arg>131072)return -EINVAL;
 cap=max_t(size_t,4096,arg);
 p=vzalloc(cap);if(!p)return -ENOMEM;
 mutex_lock(&r->lock);
 if(r->end-r->first>cap)r->first=r->end-cap;
 for(j=r->first;j<r->end;j++)p[j%cap]=r->data[j%r->cap];
 vfree(r->data);r->data=p;r->cap=cap;
 mutex_unlock(&r->lock);return 0;
}
static const struct file_operations logs={.owner=THIS_MODULE,.open=begin,.write=putlog,.read=getlog,.poll=ready,.llseek=seeklog,.compat_ioctl=resize_log,.unlocked_ioctl=resize_log};
/* Per-interface diagnostic metadata, not used to process packets. */
#include <linux/netdevice.h>
#include <linux/compat.h>
struct list_msg {int index; u8 data[32];};
static struct list_msg slots[16];
static DEFINE_MUTEX(list_lock);
static long list_cmd(struct file *file,unsigned int cmd,unsigned long ptr){
 struct list_msg msg;
 struct net_device *dev;
 void __user *p=(void __user *)ptr;
 int idx;
 if(cmd!=0x40247802 && cmd!=0x80247803){
  pr_warn_ratelimited("ros_compat: other util cmd %x from %s\n",cmd,current->comm);
  return -ENOTTY;
 }
 if(copy_from_user(&msg,p,sizeof(msg)))return -EFAULT;
 idx=msg.index;
 if(idx<=0||idx>=ARRAY_SIZE(slots))return -ENODEV;
 dev=dev_get_by_index(&init_net,idx);
 if(!dev)return -ENODEV;
 pr_warn_ratelimited("ros_compat: util %x %s ifindex=%d name=%s\n",cmd,current->comm,idx,dev->name);
 dev_put(dev);
 mutex_lock(&list_lock);
 if(cmd==0x40247802) slots[idx]=msg;
 else memcpy(msg.data,slots[idx].data,sizeof(msg.data));
 mutex_unlock(&list_lock);
 if(cmd==0x80247803 && copy_to_user(p,&msg,sizeof(msg)))return -EFAULT;
 return 0;
}
static const struct file_operations ops={.owner=THIS_MODULE,.unlocked_ioctl=list_cmd,.compat_ioctl=compat_ptr_ioctl};
static struct miscdevice utildev={.minor=MISC_DYNAMIC_MINOR,.name="util",.mode=0600,.fops=&ops};
#include <linux/of.h>
#include <linux/etherdevice.h>
#include <linux/rtnetlink.h>
#include <net/rtnetlink.h>
static bool board_port(struct net_device *dev)
{
 struct device *parent = dev->dev.parent;
 const char *driver;
 if (!parent || !parent->driver || !of_machine_is_compatible("friendlyarm,nanopi-r3s"))
  return false;
 driver = parent->driver->name;
 return !strcmp(driver, "rk_gmac-dwmac") || !strcmp(driver, "r8169");
}
static int nic_event(struct notifier_block *nb,unsigned long event,void *arg)
{
 struct net_device *dev=netdev_notifier_info_to_dev(arg);
 struct sk_buff *skb;
 struct nlmsghdr *h;
 struct ifinfomsg *info;
 char name[IFNAMSIZ]={0};
 u32 extra[22]={0};
 u32 change;
 static const u8 prefix[5]={0x52,0x54,0,0x72,0x48};
 if (!net_eq(dev_net(dev), &init_net) || dev->addr_len != ETH_ALEN)
  return NOTIFY_DONE;
 if (!board_port(dev) && (memcmp(dev->dev_addr, prefix, 5) ||
    (dev->dev_addr[5] != 1 && dev->dev_addr[5] != 2)))
  return NOTIFY_DONE;
 switch(event){
 case NETDEV_REGISTER:change=~0U;break;
 case NETDEV_UP:case NETDEV_DOWN:change=IFF_UP;break;
 default:return NOTIFY_DONE;
 }
 skb=nlmsg_new(256,GFP_KERNEL);if(!skb)return NOTIFY_DONE;
 h=nlmsg_put(skb,0,0,RTM_NEWLINK,sizeof(*info),0);
 if(!h)goto discard;
 info=nlmsg_data(h);memset(info,0,sizeof(*info));
 info->ifi_type=dev->type;info->ifi_index=dev->ifindex;
 info->ifi_flags=dev_get_flags(dev);info->ifi_change=change;
 strscpy(name,dev->name,sizeof(name));
 extra[0]=dev->mtu;
 extra[2]=board_port(dev) ? 0 : 0x29820; /* Observed only on the stock VirtIO devices. */
 if(nla_put(skb,IFLA_ADDRESS,6,dev->dev_addr)||nla_put(skb,IFLA_IFNAME,sizeof(name),name)||nla_put(skb,255,sizeof(extra),extra))goto discard;
 nlmsg_end(skb,h);
 pr_warn("ros_compat: RTM_NEWLINK %s index=%d bytes=%u flags=%x\n",name,dev->ifindex,h->nlmsg_len,info->ifi_flags);
 rtnl_notify(skb,&init_net,0,RTNLGRP_LINK,NULL,GFP_KERNEL);
 return NOTIFY_DONE;
discard:
 kfree_skb(skb);return NOTIFY_DONE;
}
static struct notifier_block notify_nic={.notifier_call=nic_event};

static int __init ros_compat_init(void)
{
	static const int protocols[] = {5, 26, 29};
	struct class *cl;
	struct device *dev;
	int i, err;

	if (!enable)
		return 0;
	pg = alloc_page(GFP_KERNEL | __GFP_ZERO);
	if (!pg)
		return -ENOMEM;
	err = misc_register(&utildev);
	if (err)
		goto free_clock;
	err = misc_register(&clk);
	if (err)
		goto remove_util;
	for (i = 0; i < ARRAY_SIZE(rings); i++) {
		mutex_init(&rings[i].lock);
		init_waitqueue_head(&rings[i].wait);
		rings[i].cap = i == 240 ? 131072 : 16384;
	}
	err = register_chrdev(60, "logring", &logs);
	if (err)
		goto remove_clock;
	cl = class_create(THIS_MODULE, "logring");
	if (IS_ERR(cl)) {
		err = PTR_ERR(cl);
		goto remove_major;
	}
	for (i = 0; i < ARRAY_SIZE(rings); i++) {
		dev = device_create(cl, NULL, MKDEV(60, i), NULL, "log%d", i);
		if (IS_ERR(dev)) {
			err = PTR_ERR(dev);
			goto remove_devices;
		}
	}
	for (i = 0; i < ARRAY_SIZE(protocols); i++) {
		listener(i, protocols[i]);
		if (!ports[i]) {
			err = -EADDRINUSE;
			goto remove_ports;
		}
	}
	err = register_netdevice_notifier(&notify_nic);
	if (err)
		goto remove_ports;
	hrtimer_init(&t, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
	t.function = tick;
	hrtimer_start(&t, ms_to_ktime(10), HRTIMER_MODE_REL);
	pr_info("ros_compat: built-in ready, jiffies util logring[0..255] notifier\n");
	return 0;

remove_ports:
	while (i)
		netlink_kernel_release(ports[--i]);
	i = ARRAY_SIZE(rings);
remove_devices:
	while (i)
		device_destroy(cl, MKDEV(60, --i));
	class_destroy(cl);
remove_major:
	unregister_chrdev(60, "logring");
remove_clock:
	misc_deregister(&clk);
remove_util:
	misc_deregister(&utildev);
free_clock:
	__free_page(pg);
	pr_err("ros_compat: init failed %d\n", err);
	return err;
}
late_initcall(ros_compat_init);
MODULE_LICENSE("GPL");
