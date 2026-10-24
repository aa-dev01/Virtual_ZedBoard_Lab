/* Project-defined SPI mode0 EEPROM. Independent C11 DSO, public API only. */
#include <vzlab/plugin_v1.h>
#include <stdlib.h>
#include <string.h>
typedef struct device {
 const vzlab_host_v1* h;vzlab_pin reset,cs,clk,mosi;vzlab_driver miso;
 unsigned char memory[256],pending[16];
 unsigned command,address,length,bytes,bits,shift,valid,last_clk,last_cs;
} device;
static vzlab_status create(const vzlab_host_v1* h,const vzlab_instance_v1* d,void** out){
 device* s;unsigned i;
 if(!h||!d||!out||h->header.abi_major!=1||h->header.struct_bytes<VZLAB_HOST_REQUIRED_BYTES||d->header.abi_major!=1||d->header.struct_bytes<sizeof(*d))return VZLAB_E_ABI;
 s=calloc(1,sizeof(*s));if(!s)return VZLAB_E_CAPACITY;
 s->h=h;s->last_cs=1;for(i=0;i<256;++i)s->memory[i]=(unsigned char)(i*29+7);*out=s;return VZLAB_OK;
}
static vzlab_status connect(void* p){
 device*s=p;vzlab_status r;const char* names[]={"reset_n","cs_n","sclk","mosi"};vzlab_pin* pins[]={&s->reset,&s->cs,&s->clk,&s->mosi};unsigned i;
 for(i=0;i<4;++i){r=s->h->resolve(s->h->context,names[i],1,VZLAB_READ|VZLAB_SUBSCRIBE,pins[i]);if(r)return r;}
 return s->h->bind(s->h->context,"miso",1,VZLAB_PUSH_PULL,&s->miso);
}
static vzlab_status drive(device*s,unsigned value,unsigned release){vzlab_logic64 v={value,0,release,1,0};return s->h->drive(s->h->context,s->miso,&v);}
static void frame(device*s){s->command=s->address=s->length=s->bytes=s->bits=s->shift=0;s->valid=1;}
static vzlab_status reset(void*p){device*s=p;frame(s);s->last_cs=1;s->last_clk=0;return drive(s,0,1);}
static vzlab_status start(void*p){return reset(p);}
static vzlab_status dispatch(void*p,const vzlab_batch_v1*b){
 device*s=p;vzlab_logic64 r,c,k,m;vzlab_status v;unsigned bit=0,i;
 if(!b||b->header.abi_major!=1||b->header.struct_bytes<sizeof(*b)||b->header.flags||b->stride<sizeof(vzlab_event)||b->stride%8||b->count>4096||(b->count&&(!b->events||(uintptr_t)b->events%8)))return VZLAB_E_ABI;
 for(i=0;i<b->count;++i){const vzlab_event*e=(const vzlab_event*)((const unsigned char*)b->events+(size_t)i*b->stride);if(e->kind!=VZLAB_EVENT_PIN||e->flags||(e->target!=s->reset&&e->target!=s->cs&&e->target!=s->clk&&e->target!=s->mosi))return VZLAB_E_ARGUMENT;}
 v=s->h->read(s->h->context,s->reset,&r);if(v)return v;
 v=s->h->read(s->h->context,s->cs,&c);if(v)return v;
 v=s->h->read(s->h->context,s->clk,&k);if(v)return v;
 v=s->h->read(s->h->context,s->mosi,&m);if(v)return v;
 if(r.x_mask||r.z_mask||c.x_mask||c.z_mask||k.x_mask||k.z_mask||m.x_mask||m.z_mask)return VZLAB_E_PLUGIN;
 if(!r.bits){frame(s);s->last_cs=(unsigned)c.bits;s->last_clk=(unsigned)k.bits;return drive(s,0,1);}
 if(c.bits){
  if(!s->last_cs&&s->valid&&s->command==2&&s->bytes==s->length+3&&s->bits==0)
   for(i=0;i<s->length;++i)s->memory[s->address+i]=s->pending[i];
  frame(s);s->last_cs=1;s->last_clk=(unsigned)k.bits;return drive(s,0,1);
 }
 if(s->last_cs){frame(s);s->last_clk=0;}
 if(k.bits&&!s->last_clk){
  s->shift=(s->shift<<1)|(unsigned)m.bits;
  if(++s->bits==8){
   if(s->bytes==0){s->command=s->shift;if(s->command!=2&&s->command!=3)s->valid=0;}
   else if(s->bytes==1)s->address=s->shift;
   else if(s->bytes==2){s->length=s->shift;if(!s->length||s->length>16||s->address+s->length>256)s->valid=0;}
   else if(s->valid&&s->bytes-3<s->length)s->pending[s->bytes-3]=(unsigned char)s->shift;
   else s->valid=0;
   ++s->bytes;s->bits=s->shift=0;
  }
 }
 /* On the final falling edge of header byte3, bytes==3/bits==0: bit7
  * of the first data byte is established before its first rising edge. */
 if(!k.bits){
  if(s->valid&&s->command==3&&s->bytes>=3&&s->bytes-3<s->length)bit=(s->memory[s->address+s->bytes-3]>>(7-s->bits))&1;
#ifdef VZLAB_SPI_BAD_DEVICE
  bit^=1;
#endif
  v=drive(s,bit,0);if(v)return v;
 }
 s->last_cs=0;s->last_clk=(unsigned)k.bits;return VZLAB_OK;
}
static vzlab_status stop(void*p){(void)p;return VZLAB_OK;}
static void destroy(void*p){free(p);}
static const vzlab_plugin_v1 api={VZLAB_HEADER(vzlab_plugin_v1),"vzlab.spi.project-eeprom/1",create,connect,reset,start,dispatch,stop,destroy,NULL};
VZLAB_EXPORT const vzlab_plugin_v1* vzlab_plugin_entry_v1(void){return &api;}
