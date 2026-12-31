#pragma once
#include "pet_history.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

/* Serialize a bounded RAM snapshot. Never hold a history or SD lock during I/O. */
typedef bool (*history_write_fn)(void *ctx,const char *bytes,size_t n);
static inline bool history_write_json(const monitor_history_t *v,history_write_fn write_chunk,void *ctx){
    if(!v || !write_chunk || v->count>HISTORY_WINDOW)return false;
    char buf[1024];
    int n=snprintf(buf,sizeof buf,"{\"enabled\":%s,\"failures\":%" PRIu32 ",\"rows\":[",
                   v->enabled?"true":"false",v->failures);
    if(n<0 || (size_t)n>=sizeof buf)return false;
    size_t used=(size_t)n;
    for(unsigned i=0;i<v->count;i++){
        const monitor_row_t *p=&v->rows[i];
        const office_metrics_t *m=&p->metrics;
        if(sizeof buf-used<320){
            if(!write_chunk(ctx,buf,used))return false;
            used=0;
        }
        n=snprintf(buf+used,sizeof buf-used,
          "%s{\"date\":%" PRIu32 ",\"minute\":%u,\"cpu\":%d,\"ram\":%d,\"disk\":%d,"
          "\"rx\":%d,\"tx\":%d,\"gateway_ms\":%d,\"gateway_loss\":%d,"
          "\"server_ms\":%d,\"server_loss\":%d,\"dns\":%d}",
          i?",":"",p->date,p->minute,m->cpu,m->ram,m->disk,m->rx,m->tx,
          m->gateway_ms,m->gateway_loss,m->server_ms,m->server_loss,m->dns);
        if(n<0 || (size_t)n>=sizeof buf-used)return false;
        used+=(size_t)n;
    }
    if(sizeof buf-used<2)return false;
    memcpy(buf+used,"]}",2);
    return write_chunk(ctx,buf,used+2);
}
