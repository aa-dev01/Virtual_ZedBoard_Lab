/* Project-defined seven-bit open-drain register device. Public C11 API only. */
#include <vzlab/plugin_v1.h>
#include <stdlib.h>
#include <string.h>
enum { RECEIVE, SLAVE_ACK, TRANSMIT, MASTER_ACK, IGNORE };
typedef struct device {
 const vzlab_host_v1* h;vzlab_pin reset,scl,sda;vzlab_driver clock,data;
 unsigned char bank[32];
 unsigned phase,next_phase,kind,bits,shift,pointer,count,ack,ack_stage,last_scl,last_sda,started;
 unsigned pending,pending_register,pending_data,stretching,tx;
} device;
static vzlab_status drive(device*s,vzlab_driver handle,unsigned pull){vzlab_logic64 v={0,0,pull?0:1,1,0};return s->h->drive(s->h->context,handle,&v);}
static vzlab_status timer_cancel(device*s){if(!s->stretching)return VZLAB_OK;s->stretching=0;return s->h->timer_cancel(s->h->context,1);}
static vzlab_status release(device*s){vzlab_status v=drive(s,s->clock,0);if(v)return v;return drive(s,s->data,0);}
static void frame(device*s){s->phase=RECEIVE;s->kind=0;s->bits=s->shift=s->count=s->pending=s->ack_stage=0;s->started=1;}
static unsigned contents(device*s){unsigned value=s->pointer<32&&s->count<16?s->bank[s->pointer]:255;
#ifdef VZLAB_I2C_BAD_DATA
 value^=1;
#endif
 return value;}
static vzlab_status transmit(device*s){s->tx=contents(s);s->bits=0;s->phase=TRANSMIT;return drive(s,s->data,!(s->tx&128));}
static vzlab_status create(const vzlab_host_v1*h,const vzlab_instance_v1*d,void**out){
 device*s;unsigned i;
 if(!h||!d||!out||h->header.abi_major!=1||h->header.struct_bytes<VZLAB_HOST_REQUIRED_BYTES||d->header.abi_major!=1||d->header.struct_bytes<sizeof(*d))return VZLAB_E_ABI;
 s=calloc(1,sizeof(*s));if(!s)return VZLAB_E_CAPACITY;s->h=h;s->last_scl=s->last_sda=1;
 for(i=0;i<16;++i){s->bank[i]=(unsigned char)(i*17+3);}
 s->bank[0]=0xa7;s->bank[1]=1;*out=s;return VZLAB_OK;
}
static vzlab_status connect(void*p){device*s=p;vzlab_status v;
 v=s->h->resolve(s->h->context,"reset_n",1,VZLAB_READ|VZLAB_SUBSCRIBE,&s->reset);if(v)return v;
 v=s->h->resolve(s->h->context,"scl",1,VZLAB_READ|VZLAB_SUBSCRIBE,&s->scl);if(v)return v;
 v=s->h->resolve(s->h->context,"sda",1,VZLAB_READ|VZLAB_SUBSCRIBE,&s->sda);if(v)return v;
 v=s->h->bind(s->h->context,"scl",1,VZLAB_OPEN_DRAIN,&s->clock);if(v)return v;
 return s->h->bind(s->h->context,"sda",1,VZLAB_OPEN_DRAIN,&s->data);
}
static vzlab_status reset(void*p){device*s=p;vzlab_status v=timer_cancel(s);if(v)return v;s->phase=IGNORE;s->started=0;s->pointer=0;s->bits=s->pending=0;s->last_scl=s->last_sda=1;return release(s);}
static vzlab_status start(void*p){return reset(p);}
static void received(device*s){
 unsigned value=s->shift;s->ack=1;s->next_phase=RECEIVE;s->pending=0;
 if(s->kind==0){
  s->ack=(value>>1)==0x52;s->kind=1;
  if(value&1)s->next_phase=TRANSMIT;
 }else if(s->kind==1){
  s->ack=value<32;if(s->ack){s->pending=1;s->pending_register=value;}s->kind=2;
 }else{
  s->ack=s->pointer>=16&&s->pointer<32&&s->count<16;
  if(s->ack){s->pending=2;s->pending_register=s->pointer;s->pending_data=value;}
 }
 if(!s->ack){s->next_phase=IGNORE;}
 s->phase=SLAVE_ACK;s->ack_stage=0;s->bits=s->shift=0;
}
static vzlab_status dispatch(void*p,const vzlab_batch_v1*b){
 device*s=p;vzlab_logic64 r,c,d;vzlab_status v;unsigned i,rise,fall;
 if(!b||b->header.abi_major!=1||b->header.struct_bytes<sizeof(*b)||b->header.flags||b->stride<sizeof(vzlab_event)||b->stride%8||b->count>4096||(b->count&&(!b->events||(uintptr_t)b->events%8)))return VZLAB_E_ABI;
 for(i=0;i<b->count;++i){const vzlab_event*e=(const vzlab_event*)((const unsigned char*)b->events+(size_t)i*b->stride);
  if(e->flags)return VZLAB_E_ARGUMENT;
  if(e->kind==VZLAB_EVENT_TIMER){if(e->cookie!=1)return VZLAB_E_ARGUMENT;if(s->stretching){s->stretching=0;v=drive(s,s->clock,0);if(v)return v;}}
  else if(e->kind!=VZLAB_EVENT_PIN||(e->target!=s->reset&&e->target!=s->scl&&e->target!=s->sda))return VZLAB_E_ARGUMENT;
 }
 v=s->h->read(s->h->context,s->reset,&r);if(v)return v;
 v=s->h->read(s->h->context,s->scl,&c);if(v)return v;
 v=s->h->read(s->h->context,s->sda,&d);if(v)return v;
 if(r.x_mask||r.z_mask)return VZLAB_E_PLUGIN;
 if(!r.bits){v=reset(s);s->last_scl=(unsigned)c.bits;s->last_sda=(unsigned)d.bits;return v;}
 /* Bus metavalues are diagnosed by the controller. The device releases its
  * transaction rather than manufacturing an ACK or propagating binary data. */
 if(c.x_mask||c.z_mask||d.x_mask||d.z_mask){s->started=0;s->phase=IGNORE;s->pending=0;v=timer_cancel(s);if(v)return v;return release(s);}
 rise=c.bits&&!s->last_scl;fall=!c.bits&&s->last_scl;
 if(c.bits&&s->last_scl&&d.bits!=s->last_sda){
  v=timer_cancel(s);if(v)return v;v=release(s);if(v)return v;
  if(!d.bits)frame(s);else{s->started=0;s->phase=IGNORE;s->pending=0;}
 }else if(s->started){
  if(rise){
   if(s->phase==RECEIVE){s->shift=(s->shift<<1)|(unsigned)d.bits;if(++s->bits==8)received(s);}
   else if(s->phase==SLAVE_ACK&&s->ack_stage==1){
    s->ack_stage=2;
    if(s->ack&&s->pending==1)s->pointer=s->pending_register;
    else if(s->ack&&s->pending==2){s->bank[s->pending_register]=(unsigned char)s->pending_data;++s->pointer;++s->count;}
    s->pending=0;
   }else if(s->phase==TRANSMIT){if(++s->bits==8){s->phase=MASTER_ACK;s->ack_stage=0;}}
   else if(s->phase==MASTER_ACK&&s->ack_stage==1){s->ack_stage=2;s->ack=!d.bits;if(s->pointer<32)++s->pointer;++s->count;}
  }
  if(fall){
   if(s->phase==SLAVE_ACK){
    if(s->ack_stage==0){
     v=drive(s,s->data,s->ack);if(v)return v;s->ack_stage=1;
     v=drive(s,s->clock,1);if(v)return v;s->stretching=1;
     v=s->h->timer_set(s->h->context,1,500000);if(v)return v;
    }else if(s->ack_stage==2){
     v=drive(s,s->data,0);if(v)return v;s->phase=s->next_phase;
     if(s->phase==TRANSMIT){v=transmit(s);if(v)return v;}
    }
   }else if(s->phase==TRANSMIT){v=drive(s,s->data,!(s->tx&(1u<<(7-s->bits))));if(v)return v;}
   else if(s->phase==MASTER_ACK){
    if(s->ack_stage==0){v=drive(s,s->data,0);if(v)return v;s->ack_stage=1;}
    else if(s->ack_stage==2){if(s->ack){v=transmit(s);if(v)return v;}else{s->phase=IGNORE;v=drive(s,s->data,0);if(v)return v;}}
   }
  }
 }
 s->last_scl=(unsigned)c.bits;s->last_sda=(unsigned)d.bits;return VZLAB_OK;
}
static vzlab_status stop(void*p){(void)p;return VZLAB_OK;}
static void destroy(void*p){free(p);}
static const vzlab_plugin_v1 api={VZLAB_HEADER(vzlab_plugin_v1),"vzlab.i2c.project-register/1",create,connect,reset,start,dispatch,stop,destroy,NULL};
VZLAB_EXPORT const vzlab_plugin_v1* vzlab_plugin_entry_v1(void){return &api;}
