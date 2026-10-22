#include <vzlab/plugin_v1.h>
#include <stdlib.h>
#include <string.h>
typedef struct state { const vzlab_host_v1* h; int fill; vzlab_pin clk; } state;
static vzlab_status create(const vzlab_host_v1* h,const vzlab_instance_v1* d,void** out) {
    state* s=(state*)calloc(1,sizeof(*s));if(!s)return VZLAB_E_CAPACITY;
    s->h=h;s->fill=strcmp(d->configuration,"fill")==0;*out=s;return VZLAB_OK;
}
static vzlab_status connect(void* p) {
    state* s=(state*)p;if(s->fill)return VZLAB_OK;
    return s->h->resolve(s->h->context,"clk",1,VZLAB_READ|VZLAB_SUBSCRIBE,&s->clk);
}
static vzlab_status reset(void* p) { (void)p;return VZLAB_OK; }
static vzlab_status start(void* p) {
    state* s=(state*)p;unsigned i;
    if(s->fill)for(i=0;i<64;i++){vzlab_status r=s->h->timer_set(s->h->context,i,1000+i);if(r)return r;}
    return VZLAB_OK;
}
static vzlab_status dispatch(void* p,const vzlab_batch_v1* b) {
    state* s=(state*)p;unsigned i;
    for(i=0;i<b->count;i++){
        const vzlab_event* e=(const vzlab_event*)((const unsigned char*)b->events+(size_t)i*b->stride);
        if(e->kind==VZLAB_EVENT_PIN&&e->value.logic.bits){
            vzlab_status r=s->h->timer_set(s->h->context,99,2);if(r)return r;
        }else if(e->kind==VZLAB_EVENT_TIMER){
            vzlab_message m={0};m.cookie=e->time_ps;
            vzlab_status r=s->h->publish(s->h->context,&m);if(r)return r;
        }
    }
    return VZLAB_OK;
}
static vzlab_status stop(void* p) { (void)p;return VZLAB_OK; }
static void destroy(void* p) { free(p); }
static const vzlab_plugin_v1 api={VZLAB_HEADER(vzlab_plugin_v1),"review.pool/1",create,connect,reset,start,dispatch,stop,destroy,NULL};
VZLAB_EXPORT const vzlab_plugin_v1* vzlab_plugin_entry_v1(void) { return &api; }
