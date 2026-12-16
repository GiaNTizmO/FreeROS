#include <linux/module.h>
#include <linux/pci.h>
#include "sdhci.h"
static const struct sdhci_ops ops={.set_clock=sdhci_set_clock,.set_bus_width=sdhci_set_bus_width,.reset=sdhci_reset,.set_uhs_signaling=sdhci_set_uhs_signaling};
static int probe(struct pci_dev *d,const struct pci_device_id *id){
 int rc=pcim_enable_device(d);if(rc)return rc;
 pci_set_master(d);
 struct sdhci_host *h=sdhci_alloc_host(&d->dev,0);
 if(IS_ERR(h))return PTR_ERR(h);
 h->hw_name="qemu";h->ops=&ops;h->irq=d->irq;h->ioaddr=pcim_iomap(d,0,0);
 if(!h->ioaddr)return -EIO;
 h->quirks=SDHCI_QUIRK_BROKEN_DMA|SDHCI_QUIRK_BROKEN_ADMA;
 return sdhci_add_host(h);
}
static const struct pci_device_id ids[]={{PCI_DEVICE_CLASS(0x080500,0xffff00)},{}};
static struct pci_driver sdt={.name="sdtest",.id_table=ids,.probe=probe};
module_pci_driver(sdt);
MODULE_LICENSE("GPL");
