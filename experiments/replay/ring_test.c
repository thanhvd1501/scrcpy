#include "ring.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <libavcodec/avcodec.h>
#include <libavutil/mem.h>

static const uint8_t avcc[] = {1,66,0,30,255,225,0,4,0x67,66,0,30,1,0,2,0x68,0xce};
static AVCodecParameters *cfg(void) {
    AVCodecParameters *v=avcodec_parameters_alloc();
    assert(v);
    v->codec_id=AV_CODEC_ID_H264;v->width=16;v->height=16;
    v->extradata=av_mallocz(sizeof(avcc)+AV_INPUT_BUFFER_PADDING_SIZE);
    assert(v->extradata);
    memcpy(v->extradata,avcc,sizeof(avcc));v->extradata_size=sizeof(avcc);return v;
}
static struct replay_ring *make(size_t cap) {
    AVCodecParameters *v=cfg();
    struct replay_ring *r=replay_ring_create(0,1,30000000,cap);
    assert(r && replay_ring_configure(r,v));
    avcodec_parameters_free(&v);return r;
}
static enum replay_result packet(struct replay_ring *r,int stream,int64_t ts,int64_t duration,
                                bool flag,bool idr,size_t payload,AVRational tb,bool side) {
    AVPacket *p=av_packet_alloc();assert(p && payload>=6);
    assert(payload<=INT_MAX && !av_new_packet(p,(int)payload));
    memset(p->data,0xcc,payload);
    uint32_t n=(uint32_t)payload-4;
    p->data[0]=(uint8_t)(n>>24);p->data[1]=(uint8_t)(n>>16);
    p->data[2]=(uint8_t)(n>>8);p->data[3]=(uint8_t)n;
    p->data[4]=idr?0x65:0x41;
    p->flags=flag?AV_PKT_FLAG_KEY:0;p->stream_index=stream;
    p->pts=p->dts=ts;p->duration=duration;
    if(side){uint8_t *d=av_packet_new_side_data(p,AV_PKT_DATA_SKIP_SAMPLES,10);assert(d);memset(d,7,10);}
    enum replay_result res=replay_ring_push(r,p,tb);
    memset(p->data,0,payload);
    av_packet_free(&p);return res;
}
static void keyframe_age(void) {
    struct replay_ring *r=make(16*1024*1024);
    AVRational tb={1,1000};
    assert(packet(r,1,0,20,false,false,8,tb,false)==REPLAY_DROPPED);
    assert(packet(r,0,0,40,true,false,8,tb,false)==REPLAY_DROPPED);
    assert(packet(r,0,40,40,false,true,8,tb,false)==REPLAY_DROPPED);
    for(int i=0;i<40;i++) {
        bool k=i%2==0;
        assert(packet(r,0,1000+i*1000,1000,k,k,8,tb,false)==REPLAY_OK);
        assert(packet(r,1,1200+i*1000,800,false,false,8,tb,true)==REPLAY_OK);
        assert(replay_ring_ready(r));
        assert(replay_ring_end_us(r)-replay_ring_start_us(r)<=30000000);
        const AVPacket *first=replay_ring_packet(r,0,NULL);
        assert(first->stream_index==0&&(first->flags&AV_PKT_FLAG_KEY)&&first->data[4]==0x65);
    }
    assert(replay_ring_start_us(r)==11000000);
    assert(replay_ring_end_us(r)==41000000);
    AVRational actual;
    const AVPacket *p=replay_ring_packet(r,1,&actual);
    assert(p->stream_index==1&&p->dts==11200&&actual.num==1&&actual.den==1000);
    assert(p->side_data_elems==1&&p->side_data[0].data[0]==7);
    replay_ring_destroy(r);
}
static void budget_and_tiny(void) {
    const size_t cap=64*1024;
    struct replay_ring *r=make(cap);
    AVRational tb={1,1000};
    for(int i=0;i<2500;i++) {
        bool k=i%4==0;
        enum replay_result res=packet(r,0,i,1,k,k,8,tb,false);
        assert(res==REPLAY_OK||res==REPLAY_DROPPED);
        assert(replay_ring_peak_bytes(r)<=cap&&replay_ring_bytes(r)<=cap);
        assert(replay_ring_count(r)<100);
        if(replay_ring_ready(r))assert(replay_ring_packet(r,0,NULL)->data[4]==0x65);
    }
    assert(replay_ring_discarded(r)>2000);
    assert(packet(r,0,2500,1,false,false,cap,tb,false)==REPLAY_DROPPED);
    assert(!replay_ring_ready(r));
    assert(packet(r,0,2501,1,false,false,8,tb,false)==REPLAY_DROPPED);
    assert(packet(r,0,2502,1,true,true,8,tb,true)==REPLAY_OK);
    assert(replay_ring_ready(r)&&replay_ring_count(r)==1);
    replay_ring_destroy(r);
}
static void discontinuities(void) {
    struct replay_ring *r=make(256*1024);
    AVRational ms={1,1000}, audio={1,48000};
    assert(packet(r,0,1000,1000,true,true,8,ms,false)==REPLAY_OK);
    assert(packet(r,1,24000,1024,false,false,8,audio,false)==REPLAY_DROPPED);
    assert(packet(r,1,50000,1024,false,false,8,audio,true)==REPLAY_OK);
    assert(packet(r,0,0,1000,false,false,8,ms,false)==REPLAY_RESET);
    assert(!replay_ring_ready(r));
    assert(packet(r,1,4800,1024,false,false,8,audio,false)==REPLAY_DROPPED);
    assert(packet(r,0,100,1000,true,true,8,ms,false)==REPLAY_OK);
    assert(replay_ring_start_us(r)==100000);
    AVCodecParameters *v=cfg();
    v->width=32;v->height=64;
    assert(replay_ring_configure(r,v));
    assert(!replay_ring_ready(r));
    assert(packet(r,0,100,1000,false,false,8,ms,false)==REPLAY_DROPPED);
    assert(packet(r,0,1100,1000,true,true,8,ms,false)==REPLAY_OK);
    replay_ring_reset(r);assert(!replay_ring_ready(r));
    AVPacket *b=av_packet_alloc();assert(b && !av_new_packet(b,8));
    b->stream_index=0;b->dts=0;b->pts=40;b->duration=40;
    assert(replay_ring_push(r,b,ms)==REPLAY_ERROR); // unsupported B/reordered PTS
    av_packet_free(&b);
    assert(!replay_ring_ready(r));
    v->extradata_size=6;
    assert(!replay_ring_configure(r,v));
    assert(packet(r,0,0,1000,true,true,8,ms,false)==REPLAY_ERROR);
    avcodec_parameters_free(&v);replay_ring_destroy(r);
}
static void cross_stream_trim(void) {
    struct replay_ring *r=make(256*1024);
    AVRational ms={1,1000}, samples={1,48000};
    assert(packet(r,0,0,1000,true,true,8,ms,false)==REPLAY_OK);
    assert(packet(r,1,24000,1024,false,false,8,samples,false)==REPLAY_OK);
    assert(packet(r,0,2000,1000,true,true,8,ms,false)==REPLAY_OK);
    // Demux interleave can supply a late audio packet preceding this IDR.
    assert(packet(r,1,95000,1024,false,false,8,samples,false)==REPLAY_OK);
    assert(packet(r,1,100000,1024,false,false,8,samples,true)==REPLAY_OK);
    assert(packet(r,0,30000,1000,false,false,8,ms,false)==REPLAY_OK);
    assert(replay_ring_start_us(r)==2000000);
    assert(replay_ring_count(r)==3);
    const AVPacket *retained=replay_ring_packet(r,1,NULL);
    assert(retained->stream_index==1&&retained->dts==100000);
    assert(replay_ring_end_us(r)==31000000);
    assert(replay_ring_peak_bytes(r)<=256*1024);
    replay_ring_destroy(r);
}
static void invalid_config_event(void) {
    struct replay_ring *r=make(256*1024);
    AVRational ms={1,1000};
    assert(packet(r,0,0,40,true,true,8,ms,false)==REPLAY_OK);
    AVPacket *p=av_packet_alloc();assert(p && !av_new_packet(p,8));
    p->stream_index=0;p->dts=p->pts=40;p->duration=40;
    uint8_t *d=av_packet_new_side_data(p,AV_PKT_DATA_NEW_EXTRADATA,2);
    assert(d);d[0]=0;d[1]=1;
    assert(replay_ring_push(r,p,ms)==REPLAY_ERROR);
    assert(!replay_ring_ready(r));
    av_packet_free(&p);replay_ring_destroy(r);
}
int main(void) {
    keyframe_age();budget_and_tiny();discontinuities();cross_stream_trim();invalid_config_event();
    puts("Replay ring: 5 cases passed (IDR/age/A-V, byte+slot bounds, epochs, cross-stream trim, invalid config)");
    return 0;
}
