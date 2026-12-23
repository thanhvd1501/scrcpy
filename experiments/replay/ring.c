#include "ring.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <libavcodec/avcodec.h>
#include <libavutil/mathematics.h>
#include <libavutil/mem.h>

/* Budget accounts for reserved slots, copied config, exact packet payload,
 * required FFmpeg padding, packet and side-data structs and a conservative
 * fixed allocator/ref metadata charge per allocation. It is a logical
 * allocation budget, not process RSS (input and mux buffers are separate).
 */
#define MAX_SLOTS 4096
#define MAX_SIDE 32
#define CHARGE 256u
#define CONFIG_LIMIT (64u * 1024u)
#define MAX_WINDOW_US INT64_C(30000000)
#define NO_TS AV_NOPTS_VALUE
#define SAFE_TS (INT64_C(1) << 60)

struct slot {
    AVPacket *packet;
    AVRational tb;
    int64_t start, end;
    size_t bytes;
    bool key;
};
struct replay_ring {
    struct slot *slots;
    size_t capacity, first, count, bytes, peak, cap;
    int video, audio, nal_size;
    int64_t window, watermark, last[2];
    uint8_t *config;
    size_t config_size;
    bool valid;
    uint64_t discarded;
};

static bool add_size(size_t *a,size_t b) {
    if (b > SIZE_MAX-*a) return false;
    *a+=b; return true;
}
static struct slot *at(struct replay_ring *r,size_t i) {
    return &r->slots[(r->first+i)%r->capacity];
}
static const struct slot *cat(const struct replay_ring *r,size_t i) {
    return &r->slots[(r->first+i)%r->capacity];
}
static void count_discard(struct replay_ring *r) {
    if (r->discarded != UINT64_MAX) r->discarded++;
}
static void drop_one(struct replay_ring *r) {
    struct slot *s=at(r,0);
    r->bytes-=s->bytes;
    av_packet_free(&s->packet);
    r->first=(r->first+1)%r->capacity;
    r->count--; count_discard(r);
}
static void trim_to_key(struct replay_ring *r) {
    while(r->count && !cat(r,0)->key) drop_one(r);
    if (!r->count) return;
    // Input interleaving may place an older AAC DTS after the next video IDR.
    // Compact in place so that no packet predating the new origin is exposed.
    int64_t origin=cat(r,0)->start;
    size_t kept=1;
    for(size_t i=1;i<r->count;i++) {
        struct slot *s=at(r,i);
        if(s->start<origin) {
            r->bytes-=s->bytes;
            av_packet_free(&s->packet);
            count_discard(r);
        } else {
            if(kept!=i)*at(r,kept)=*s;
            kept++;
        }
    }
    r->count=kept;
}
static void drop_gop(struct replay_ring *r) {
    if(r->count) drop_one(r);
    trim_to_key(r);
}
static void flush(struct replay_ring *r) {
    while(r->count) drop_one(r);
}
void replay_ring_reset(struct replay_ring *r) {
    if(!r) return;
    flush(r); r->last[0]=r->last[1]=r->watermark=NO_TS;
}
struct replay_ring *replay_ring_create(int v,int a,int64_t window,size_t cap) {
    if(v<0 || a< -1 || a==v || window<=0 || window>MAX_WINDOW_US) return NULL;
    size_t base=sizeof(struct replay_ring)+2*CHARGE;
    if(cap<=base+sizeof(struct slot)) return NULL;
    size_t capacity=(cap-base)/(sizeof(struct slot)+sizeof(AVPacket)+3*CHARGE);
    if(!capacity) capacity=1;
    if(capacity>MAX_SLOTS) capacity=MAX_SLOTS;
    struct replay_ring *r=calloc(1,sizeof(*r));
    if(!r) return NULL;
    r->slots=calloc(capacity,sizeof(*r->slots));
    if(!r->slots){free(r);return NULL;}
    r->capacity=capacity;r->cap=cap;r->window=window;r->video=v;r->audio=a;
    r->bytes=r->peak=base+capacity*sizeof(struct slot);
    r->last[0]=r->last[1]=r->watermark=NO_TS;
    return r;
}
void replay_ring_destroy(struct replay_ring *r) {
    if(!r)return;
    flush(r); av_free(r->config); free(r->slots); free(r);
}
static uint32_t read_be(const uint8_t *p,int n) {
    uint32_t v=0;for(int i=0;i<n;i++)v=(v<<8)|p[i];return v;
}
static size_t next_start(const uint8_t *p,size_t n,size_t from,size_t *len) {
    for(size_t i=from;i+2<n;i++) {
        if(p[i]==0&&p[i+1]==0) {
            if(p[i+2]==1){*len=3;return i;}
            if(i+3<n && p[i+2]==0&&p[i+3]==1){*len=4;return i;}
        }
    }
    return n;
}
static bool annex_types(const uint8_t *p,size_t n,bool *sps,bool *pps,bool *idr) {
    size_t len=0, start=next_start(p,n,0,&len);
    if(start==n) return false;
    while(start<n) {
        size_t begin=start+len;
        size_t next=next_start(p,n,begin,&len);
        if(begin>=n || begin>=next) return false;
        int type=p[begin]&31;
        if(type==7 && next-begin>=4) *sps=true;
        if(type==8 && next-begin>=2) *pps=true;
        if(type==5 && next-begin>=2) *idr=true;
        start=next;
    }
    return true;
}
static bool config_valid(const uint8_t *p,size_t n,int *width) {
    bool sps=false,pps=false,idr=false;
    if(n>=7&&p[0]==1) {
        *width=(p[4]&3)+1;
        if(*width==3)return false;
        size_t pos=6;
        unsigned count=p[5]&31;
        if(!count)return false;
        for(unsigned i=0;i<count;i++) {
            if(n-pos<2)return false;
            unsigned x=read_be(p+pos,2);pos+=2;
            if(x<4||x>n-pos||(p[pos]&31)!=7)return false;
            sps=true;pos+=x;
        }
        if(pos==n)return false;
        count=p[pos++];
        for(unsigned i=0;i<count;i++) {
            if(n-pos<2)return false;
            unsigned x=read_be(p+pos,2);pos+=2;
            if(x<2||x>n-pos||(p[pos]&31)!=8)return false;
            pps=true;pos+=x;
        }
    } else {
        *width=0;
        if(!annex_types(p,n,&sps,&pps,&idr))return false;
    }
    return sps&&pps;
}
bool replay_ring_configure(struct replay_ring *r,const AVCodecParameters *v) {
    if(!r)return false;
    replay_ring_reset(r);r->valid=false;
    if(r->config){r->bytes-=r->config_size+CHARGE;av_freep(&r->config);}
    r->config_size=0;
    if(!v||v->codec_id!=AV_CODEC_ID_H264||v->width<=0||v->height<=0
       ||v->extradata_size<=0||!v->extradata||(size_t)v->extradata_size>CONFIG_LIMIT)
        return false;
    size_t n=(size_t)v->extradata_size;
    if(!config_valid(v->extradata,n,&r->nal_size)||n+CHARGE>r->cap-r->bytes)return false;
    r->config=av_memdup(v->extradata,n);
    if(!r->config)return false;
    r->config_size=n;r->bytes+=n+CHARGE;
    if(r->bytes>r->peak)r->peak=r->bytes;
    r->valid=true;
    return true;
}
static bool is_idr(const struct replay_ring *r,const AVPacket *p) {
    if(!(p->flags&AV_PKT_FLAG_KEY))return false;
    bool idr=false;
    if(r->nal_size) {
        size_t n=(size_t)p->size,pos=0;
        while(pos<n) {
            if(n-pos<(size_t)r->nal_size)return false;
            uint32_t len=read_be(p->data+pos,r->nal_size);pos+=r->nal_size;
            if(!len||len>n-pos)return false;
            if((p->data[pos]&31)==5&&len>=2)idr=true;
            pos+=len;
        }
    } else {
        bool sps=false,pps=false;
        if(!annex_types(p->data,p->size,&sps,&pps,&idr)) return false;
    }
    return idr;
}
static bool packet_cost(const AVPacket *p,size_t *cost) {
    if(p->size<=0 || !p->data || p->side_data_elems<0 || p->side_data_elems>MAX_SIDE
       || (p->side_data_elems && !p->side_data))return false;
    size_t n=sizeof(AVPacket)+AV_INPUT_BUFFER_PADDING_SIZE+3*CHARGE;
    if(!add_size(&n,p->size))return false;
    if(p->side_data_elems) {
        if(!add_size(&n,CHARGE+p->side_data_elems*sizeof(AVPacketSideData)))return false;
        for(int i=0;i<p->side_data_elems;i++) {
            const AVPacketSideData *s=&p->side_data[i];
            if((s->size&&!s->data)|| !add_size(&n,s->size)
                || !add_size(&n,AV_INPUT_BUFFER_PADDING_SIZE+CHARGE))return false;
        }
    }
    *cost=n;return true;
}
static AVPacket *copy_packet(const AVPacket *p) {
    AVPacket *q=av_packet_alloc();
    if(!q)return NULL;
    if(av_new_packet(q,p->size)<0)goto fail;
    memcpy(q->data,p->data,p->size);
    q->pts=p->pts;q->dts=p->dts;q->duration=p->duration;q->pos=p->pos;
    q->stream_index=p->stream_index;q->flags=p->flags;q->time_base=p->time_base;
    for(int i=0;i<p->side_data_elems;i++) {
        const AVPacketSideData *s=&p->side_data[i];
        uint8_t *out=av_packet_new_side_data(q,s->type,s->size);
        if(!out)goto fail;
        if(s->size)memcpy(out,s->data,s->size);
    }
    return q;
fail: av_packet_free(&q);return NULL;
}
static bool times(const AVPacket *p,AVRational tb,int64_t *start,int64_t *end) {
    if(tb.num<=0||tb.den<=0||p->pts==NO_TS||p->dts==NO_TS||p->pts!=p->dts
       ||p->duration<=0||p->dts>INT64_MAX-p->duration)return false;
    AVRational us={1,1000000};
    *start=av_rescale_q_rnd(p->dts,tb,us,AV_ROUND_DOWN);
    *end=av_rescale_q_rnd(p->dts+p->duration,tb,us,AV_ROUND_UP);
    return *start>=-SAFE_TS&&*end<=SAFE_TS&&*end>*start;
}
enum replay_result replay_ring_push(struct replay_ring *r,const AVPacket *p,AVRational tb) {
    if(!r||!p||!r->valid)return REPLAY_ERROR;
    if(p->stream_index!=r->video && p->stream_index!=r->audio)return REPLAY_DROPPED;
    size_t cost;
    int64_t start,end;
    if(!packet_cost(p,&cost)||!times(p,tb,&start,&end)){
        replay_ring_reset(r);count_discard(r);return REPLAY_ERROR;
    }
    bool video=p->stream_index==r->video,reset=false;
    if(video) {
        for(int i=0;i<p->side_data_elems;i++) {
            const AVPacketSideData *s=&p->side_data[i];
            if(s->type==AV_PKT_DATA_PARAM_CHANGE || (s->type==AV_PKT_DATA_NEW_EXTRADATA &&
                (s->size!=r->config_size || memcmp(s->data,r->config,s->size)))) {
                replay_ring_reset(r);r->valid=false;count_discard(r);return REPLAY_ERROR;
            }
        }
    }
    int which=video?0:1;
    if(r->last[which]!=NO_TS&&start<=r->last[which]){
        replay_ring_reset(r);reset=true;
    }
    r->last[which]=start;
    if(r->count && start<cat(r,0)->start) {
        count_discard(r);
        return REPLAY_DROPPED;
    }
    if(r->watermark==NO_TS||end>r->watermark)r->watermark=end;
    bool key=video&&is_idr(r,p);
    // Strict window; GOP-aware eviction never leaves an undecodable P frame.
    while(r->count && (r->watermark-cat(r,0)->start>r->window
          || cost>r->cap-r->bytes||r->count==r->capacity))drop_gop(r);
    if((!r->count&&!key)||(r->count&&start<cat(r,0)->start)
       ||r->watermark-start>r->window||cost>r->cap-r->bytes){
        count_discard(r);return reset?REPLAY_RESET:REPLAY_DROPPED;
    }
    AVPacket *q=copy_packet(p);
    if(!q){replay_ring_reset(r);count_discard(r);return REPLAY_ERROR;}
    *at(r,r->count++)=(struct slot){q,tb,start,end,cost,key};
    r->bytes+=cost;if(r->bytes>r->peak)r->peak=r->bytes;
    return reset?REPLAY_RESET:REPLAY_OK;
}
size_t replay_ring_count(const struct replay_ring *r){return r?r->count:0;}
const AVPacket *replay_ring_packet(const struct replay_ring *r,size_t index,AVRational *tb) {
    if(!r||index>=r->count)return NULL;
    const struct slot *s=cat(r,index);
    if(tb)*tb=s->tb;
    return s->packet;
}
bool replay_ring_ready(const struct replay_ring *r){return r&&r->valid&&r->count&&cat(r,0)->key;}
size_t replay_ring_bytes(const struct replay_ring *r){return r?r->bytes:0;}
size_t replay_ring_peak_bytes(const struct replay_ring *r){return r?r->peak:0;}
uint64_t replay_ring_discarded(const struct replay_ring *r){return r?r->discarded:0;}
int64_t replay_ring_start_us(const struct replay_ring *r){return replay_ring_ready(r)?cat(r,0)->start:NO_TS;}
int64_t replay_ring_end_us(const struct replay_ring *r){
    if(!replay_ring_ready(r))return NO_TS;
    int64_t end=cat(r,0)->end;
    for(size_t i=1;i<r->count;i++)if(cat(r,i)->end>end)end=cat(r,i)->end;
    return end;
}
