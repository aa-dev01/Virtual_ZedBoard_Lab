// SPDX-License-Identifier: MIT
// Built-in fixed-platform driver. No unbind/remove: coherent buffers survive a
// quarantined operation until whole-platform cold restart discards guest RAM.
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/miscdevice.h>
#include <linux/dma-mapping.h>
#include <linux/interrupt.h>
#include <linux/completion.h>
#include <linux/mutex.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include <linux/ktime.h>
#include "dma_registers.h"
#include "uapi.h"
struct lab_dma {
    struct device *dev;void __iomem *regs;
    void *source,*destination;dma_addr_t source_dma,destination_dma;
    struct miscdevice misc;struct mutex lock;struct completion completion;
    atomic_t opened;u32 interrupts;bool quarantined;
};
static irqreturn_t lab_irq(int irq,void *arg)
{
    struct lab_dma *d=arg;u32 s=readl(d->regs+DMA_STATUS);(void)irq;
    if(!(s&(DMA_DONE|DMA_FAILED|DMA_CANCELLED)))return IRQ_NONE;
    writel(0,d->regs+DMA_IRQ_ENABLE);readl(d->regs+DMA_IRQ_ENABLE);
    d->interrupts++;complete(&d->completion);return IRQ_HANDLED;
}
static int lab_open(struct inode *inode,struct file *file)
{
    struct lab_dma *d=container_of(file->private_data,struct lab_dma,misc);(void)inode;
    if(atomic_cmpxchg(&d->opened,0,1))return -EBUSY;
    file->private_data=d;return nonseekable_open(inode,file);
}
static int lab_release(struct inode *inode,struct file *file)
{
    struct lab_dma *d=file->private_data;(void)inode;atomic_set(&d->opened,0);return 0;
}
// Named direct-GDB observation point, one NOP; not a delay or progress fix.
static noinline void lab_dma_started(void){asm volatile("nop":::"memory");}
static long lab_ioctl(struct file *file,unsigned int cmd,unsigned long arg)
{
    struct lab_dma *d=file->private_data;struct vzlab_dma_job *j;u32 s;int rc=0;u64 start;
    if(cmd!=VZLAB_DMA_RUN)return -ENOTTY;
    j=memdup_user((void __user *)arg,sizeof(*j));if(IS_ERR(j))return PTR_ERR(j);
    // Check before ownership/admission: invalid input cannot change buffers/RTL.
    if(j->length<4 || j->length>DMA_MAX_LENGTH || j->length%4 || j->source_offset%4 || j->destination_offset%4 ||
       (u64)j->source_offset+j->length>VZLAB_DMA_BUFFER || (u64)j->destination_offset+j->length>VZLAB_DMA_BUFFER){rc=-EINVAL;goto free;}
    if(mutex_lock_interruptible(&d->lock)){rc=-ERESTARTSYS;goto free;}
    if(d->quarantined){rc=-EIO;goto unlock;}
    s=readl(d->regs+DMA_STATUS);if(s){rc=-EBUSY;goto unlock;}
    memcpy(d->source,j->source,VZLAB_DMA_BUFFER);memcpy(d->destination,j->destination,VZLAB_DMA_BUFFER);
    dma_wmb();reinit_completion(&d->completion);
    writel(lower_32_bits(d->source_dma)+j->source_offset,d->regs+DMA_SRC);
    writel(lower_32_bits(d->destination_dma)+j->destination_offset,d->regs+DMA_DST);
    writel(j->length,d->regs+DMA_LENGTH);writel(j->tag,d->regs+DMA_TAG);
    writel(1,d->regs+DMA_IRQ_ENABLE);start=ktime_get_ns();writel(DMA_START,d->regs+DMA_COMMAND);
    if(j->length==DMA_MAX_LENGTH)lab_dma_started();
    // After admission, signals/close cannot release ownership early.
    if(!wait_for_completion_timeout(&d->completion,msecs_to_jiffies(1000))){
        writel(DMA_CANCEL,d->regs+DMA_COMMAND);
        rc=readl_poll_timeout(d->regs+DMA_STATUS,s,!(s&(DMA_BUSY|DMA_ADAPTER_ACTIVE)),100,1000000);
        if(rc){d->quarantined=true;dev_err(d->dev,"DMA cancellation unquiesced: buffers quarantined until cold restart\n");rc=-ETIMEDOUT;goto unlock;}
        rc=-ETIMEDOUT;
    }
    s=readl(d->regs+DMA_STATUS);
    if(s&(DMA_BUSY|DMA_ADAPTER_ACTIVE)){d->quarantined=true;rc=-EIO;goto unlock;}
    dma_rmb();j->status=s;j->bytes=readl(d->regs+DMA_BYTES);j->error=readl(d->regs+DMA_ERROR);
    j->interrupts=d->interrupts;j->elapsed_ns=ktime_get_ns()-start;
    if(readl(d->regs+DMA_TAG)!=j->tag || s!=DMA_DONE || j->bytes!=j->length || j->error)rc=rc?:-EIO;
    memcpy(j->source,d->source,VZLAB_DMA_BUFFER);memcpy(j->destination,d->destination,VZLAB_DMA_BUFFER);
    writel(0,d->regs+DMA_IRQ_ENABLE);writel(1,d->regs+DMA_IRQ_ACK);
    if(readl(d->regs+DMA_STATUS)){d->quarantined=true;rc=-EIO;}
    if(copy_to_user((void __user *)arg,j,sizeof(*j)))rc=-EFAULT;
unlock:mutex_unlock(&d->lock);
free:kfree(j);return rc;
}
static const struct file_operations lab_ops={.owner=THIS_MODULE,.open=lab_open,.release=lab_release,.unlocked_ioctl=lab_ioctl,.llseek=NULL};
static int lab_probe(struct platform_device *pdev)
{
    struct device *dev=&pdev->dev;struct lab_dma *d;int irq,rc;
    d=devm_kzalloc(dev,sizeof(*d),GFP_KERNEL);if(!d)return -ENOMEM;d->dev=dev;
    d->regs=devm_platform_ioremap_resource(pdev,0);if(IS_ERR(d->regs))return PTR_ERR(d->regs);
    if(readl(d->regs+DMA_ID)!=DMA_ID_VALUE || readl(d->regs+DMA_STATUS))return -ENODEV;
    rc=dma_set_mask_and_coherent(dev,DMA_BIT_MASK(27));if(rc)return rc;
    d->source=dma_alloc_coherent(dev,VZLAB_DMA_BUFFER,&d->source_dma,GFP_KERNEL);if(!d->source)return -ENOMEM;
    d->destination=dma_alloc_coherent(dev,VZLAB_DMA_BUFFER,&d->destination_dma,GFP_KERNEL);
    if(!d->destination){rc=-ENOMEM;goto source;}
    if((u64)d->source_dma+VZLAB_DMA_BUFFER>DMA_DDR_END || (u64)d->destination_dma+VZLAB_DMA_BUFFER>DMA_DDR_END){rc=-ERANGE;goto buffers;}
    mutex_init(&d->lock);init_completion(&d->completion);atomic_set(&d->opened,0);
    irq=platform_get_irq(pdev,0);if(irq<0){rc=irq;goto buffers;}
    rc=devm_request_irq(dev,irq,lab_irq,0,"vzlab-dma",d);if(rc)goto buffers;
    d->misc=(struct miscdevice){.minor=MISC_DYNAMIC_MINOR,.name="vzlab-dma",.fops=&lab_ops,.parent=dev};
    rc=misc_register(&d->misc);if(rc)goto buffers;
    dev_info(dev,"managed DMA coherent buffers allocated, GIC IRQ %d, fixed lifetime\n",irq);return 0;
buffers:dma_free_coherent(dev,VZLAB_DMA_BUFFER,d->destination,d->destination_dma);
source:dma_free_coherent(dev,VZLAB_DMA_BUFFER,d->source,d->source_dma);return rc;
}
static const struct of_device_id lab_match[]={{.compatible="vzlab,managed-dma-v1"},{}};
static struct platform_driver lab_driver={.probe=lab_probe,.driver={.name="vzlab-dma",.of_match_table=lab_match,.suppress_bind_attrs=true}};
builtin_platform_driver(lab_driver);
