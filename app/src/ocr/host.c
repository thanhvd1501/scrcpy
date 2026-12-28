#include "host.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#ifdef _WIN32
#include <SDL3/SDL.h>
#include "events.h"
#include "util/process.h"
#include "util/str.h"

struct job {
    struct sc_ocr_identity id;
    uint8_t *pixels;
    uint32_t width,height;
    char source[64], target[4];
};
#define TRANSLATE_CACHE_SIZE 128
#define TRANSLATE_CACHE_BYTES (2u*1024u*1024u)
struct cached_translation {
    char *original,*translation;
    char source[64],target[4];
    uint64_t age;
    size_t bytes;
};
struct sc_ocr_host {
    char *worker;
    char *fixture;
    // Frozen local runtime/model configuration for this session; model change
    // requires reopening the session and naturally invalidates the RAM cache.
    char *python,*script,*model,*runtime;
    struct cached_translation cache[TRANSLATE_CACHE_SIZE];
    size_t cache_bytes;
    uint64_t cache_clock;
    SDL_Mutex *lock;
    SDL_Condition *wake;
    SDL_Thread *runner,*watchdog;
    bool stopping,wanted_valid,has_result;
    struct sc_ocr_identity wanted;
    struct job pending;
    struct sc_ocr_result result;
    sc_pid pid;
    uint64_t deadline;
    bool timed_out;
};

static void
erase(void *data,size_t len) {
    volatile uint8_t *p=data;
    while (len--) *p++=0;
}

static void
job_clear(struct job *j) {
    if (j->pixels) {
        erase(j->pixels,(size_t)j->width*j->height);
        free(j->pixels);
    }
    memset(j,0,sizeof(*j));
}

static bool
local_path_ok(const char *s,bool directory) {
    if (!s || strlen(s)<4 || strlen(s)>=4096 || !((s[0]>='a'&&s[0]<='z')||(s[0]>='A'&&s[0]<='Z'))
            || s[1]!=':' || (s[2]!='/' && s[2]!='\\')
            ) return false;
    wchar_t *wide=sc_str_to_wchars(s);
    if (!wide) return false;
    wchar_t drive[4]={wide[0],L':',L'\\',0};
    UINT type=GetDriveTypeW(drive);
    DWORD attrs=GetFileAttributesW(wide);
    free(wide);
    return (type==DRIVE_FIXED || type==DRIVE_REMOVABLE)
        && attrs!=INVALID_FILE_ATTRIBUTES
        && !(attrs&FILE_ATTRIBUTE_REPARSE_POINT)
        && (!!(attrs&FILE_ATTRIBUTE_DIRECTORY)==directory);
}

static bool
path_ok(const char *s) {
    return s && strlen(s)>=7 && !SDL_strcasecmp(s+strlen(s)-4,".exe")
        && local_path_ok(s,false);
}

static bool
valid_languages(const char *source,const char *target) {
    if (!source || !target) return false;
    size_t n=strlen(source), m=strlen(target), part=0, primary=0;
    if (n<2 || n>=64 || m<2 || m>3) return false;
    for (size_t i=0;i<n;++i) {
        char c=source[i];
        bool letter=(c>='a'&&c<='z')||(c>='A'&&c<='Z');
        if (c=='-') {
            if (!part || part>8) return false;
            if (!primary) {
                if (part<2 || part>3) return false;
                primary=part;
            }
            part=0;
        } else {
            if (!letter && (!primary || c<'0'||c>'9')) return false;
            ++part;
        }
    }
    if (!part || part>8 || (!primary && (part<2||part>3))) return false;
    for (size_t i=0;i<m;++i) if (target[i]<'a'||target[i]>'z') return false;
    return true;
}

static void
wipe_free(char *s) {
    if (s) { erase(s,strlen(s)); free(s); }
}

static void
cache_remove(struct sc_ocr_host *h,struct cached_translation *e) {
    if (!e->age) return;
    wipe_free(e->original);wipe_free(e->translation);
    h->cache_bytes-=e->bytes;
    memset(e,0,sizeof(*e));
}
static void
cache_clear(struct sc_ocr_host *h) {
    for (size_t i=0;i<TRANSLATE_CACHE_SIZE;++i) cache_remove(h,&h->cache[i]);
    h->cache_clock=0;
}
static struct cached_translation *
cache_oldest(struct sc_ocr_host *h) {
    struct cached_translation *oldest=&h->cache[0];
    for (size_t i=1;i<TRANSLATE_CACHE_SIZE;++i)
        if (h->cache[i].age<oldest->age) oldest=&h->cache[i];
    return oldest;
}
static char *
copy_string(const char *s) {
    size_t len=strlen(s)+1;
    char *r=malloc(len);
    if (r) memcpy(r,s,len);
    return r;
}
static char *
cache_lookup(struct sc_ocr_host *h,const char *source,const char *target,const char *original) {
    for (size_t i=0;i<TRANSLATE_CACHE_SIZE;++i) {
        struct cached_translation *e=&h->cache[i];
        if (e->age&&!strcmp(e->source,source)&&!strcmp(e->target,target)&&!strcmp(e->original,original)) {
            e->age=++h->cache_clock;
            return copy_string(e->translation);
        }
    }
    return NULL;
}
static void
cache_store(struct sc_ocr_host *h,const char *source,const char *target,
            const char *original,const char *translated) {
    size_t bytes=strlen(original)+strlen(translated)+2;
    if (bytes>TRANSLATE_CACHE_BYTES) return;
    char *a=copy_string(original),*b=copy_string(translated);
    if (!a||!b) {wipe_free(a);wipe_free(b);return;}
    while (h->cache_bytes>TRANSLATE_CACHE_BYTES-bytes) {
        struct cached_translation *e=cache_oldest(h);
        // If some slots are empty, find the oldest nonempty entry instead.
        if (!e->age)
            for (size_t i=0;i<TRANSLATE_CACHE_SIZE;++i)
                if (h->cache[i].age&&(!e->age||h->cache[i].age<e->age)) e=&h->cache[i];
        cache_remove(h,e);
    }
    struct cached_translation *e=cache_oldest(h);
    cache_remove(h,e);
    e->original=a;e->translation=b;e->bytes=bytes;e->age=++h->cache_clock;
    memcpy(e->source,source,strlen(source)+1);
    memcpy(e->target,target,strlen(target)+1);
    h->cache_bytes+=bytes;
}

static bool
write_all(sc_pipe pipe,const uint8_t *data,size_t len) {
    while (len) {
        DWORD wrote=0, n=(DWORD)(len>16384?16384:len);
        if (!WriteFile(pipe,data,n,&wrote,NULL) || !wrote || wrote>n) return false;
        data+=wrote; len-=wrote;
    }
    return true;
}

static bool
wanted(struct sc_ocr_host *h,struct sc_ocr_identity id) {
    return !h->stopping && h->wanted_valid && sc_ocr_id_equal(h->wanted,id);
}

static void
completed(struct sc_ocr_host *h,struct sc_ocr_result *r) {
    bool deliver=false;
    SDL_LockMutex(h->lock);
    if (wanted(h,r->id)) {
        sc_ocr_result_destroy(&h->result);
        h->result=*r; memset(r,0,sizeof(*r));
        h->has_result=true; deliver=true;
    }
    SDL_UnlockMutex(h->lock);
    if (deliver) {
        SDL_Event event;
        SDL_zero(event);
        event.type=SC_EVENT_OCR_RESULT;
        SDL_PushEvent(&event); // carries no private data/pointer
    }
    sc_ocr_result_destroy(r);
}

static int SDLCALL
watchdog(void *userdata) {
    struct sc_ocr_host *h=userdata;
    SDL_LockMutex(h->lock);
    while (!h->stopping) {
        if (!h->pid) {
            SDL_WaitCondition(h->wake,h->lock);
            continue;
        }
        uint64_t now=SDL_GetTicks();
        if (!h->timed_out && now>=h->deadline) {
            h->timed_out=true;
            sc_process_terminate(h->pid);
        }
        SDL_WaitConditionTimeout(h->wake,h->lock,20);
    }
    SDL_UnlockMutex(h->lock);
    return 0;
}

static bool
register_process(struct sc_ocr_host *h,sc_pid pid,struct sc_ocr_identity id,
                 uint32_t deadline_ms) {
    SDL_LockMutex(h->lock);
    h->pid=pid; h->timed_out=false;
    h->deadline=SDL_GetTicks()+deadline_ms;
    bool allowed=wanted(h,id);
    if (!allowed) sc_process_terminate(pid);
    SDL_BroadcastCondition(h->wake);
    SDL_UnlockMutex(h->lock);
    return allowed;
}
static sc_exit_code
reap_process(struct sc_ocr_host *h,sc_pid pid,bool *expired) {
    sc_exit_code code=sc_process_wait(pid,false);
    SDL_LockMutex(h->lock);
    *expired=h->timed_out;
    h->pid=SC_PROCESS_NONE;
    SDL_BroadcastCondition(h->wake);
    SDL_UnlockMutex(h->lock);
    sc_process_close(pid);
    return code;
}

static void
translate_result(struct sc_ocr_host *h,struct sc_ocr_result *r,
                 const char *source,const char *target) {
    // Keep OCR text even if the optional local model is missing or times out.
    // Fixtures never invoke the translator, including when a model is installed.
    if (h->fixture || r->status!=SC_OCR_OK || !r->original
            || r->translation_status!=SC_OCR_NO_MODEL || !h->python) return;
    size_t len=strlen(r->original);
    if (!len || len>32768) {r->translation_status=SC_OCR_TRANSLATION_INVALID;return;}
    char code[4]={0};
    size_t n=strcspn(source,"-");
    if (n>3) {r->translation_status=SC_OCR_TRANSLATION_UNSUPPORTED;return;}
    for (size_t i=0;i<n;++i) {
        char c=source[i];
        code[i]=c>='A'&&c<='Z'? (char)(c+'a'-'A'):c;
    }
    if (!strcmp(code,"nb")||!strcmp(code,"nn")) memcpy(code,"no",3);
    else if (!strcmp(code,"iw")) memcpy(code,"he",3);
    else if (!strcmp(code,"in")) memcpy(code,"id",3);
    else if (!strcmp(code,"ji")) memcpy(code,"yi",3);
    if (!strcmp(code,target)) {
        r->translation_status=SC_OCR_TRANSLATION_UNSUPPORTED;return;
    }
    SDL_LockMutex(h->lock);
    bool active=wanted(h,r->id);
    char *cached=active?cache_lookup(h,source,target,r->original):NULL;
    SDL_UnlockMutex(h->lock);
    if (!active) return;
    if (cached) {
        r->translation=cached;
        r->translation_status=SC_OCR_TRANSLATED;return;
    }
    // Fixed trusted paths only. The original text travels exclusively in stdin;
    // never command line, Rust manager JSONL, filesystem, or console.
    const char *argv[]={h->python,"-I","-B","-S",h->script,"--runtime-dir",h->runtime,
                        "--model",h->model,"--source",code,"--target",target,NULL};
    sc_pid pid; sc_pipe pin,pout;
    enum sc_process_result spawned=sc_process_execute_p(argv,&pid,
                SC_PROCESS_NO_STDOUT|SC_PROCESS_NO_STDERR,&pin,&pout,NULL);
    if (spawned!=SC_PROCESS_SUCCESS) return;
    // The optional model has a separate bounded cold-start deadline. The OCR
    // deadline stays unchanged; translation timeout never destroys OCR text.
    bool allowed=register_process(h,pid,r->id,10000);
    bool ok=allowed&&write_all(pin,(const uint8_t *)r->original,len);
    sc_pipe_close(pin);
    char *output=malloc(SC_OCR_MAX_REPLY+1);
    size_t count=0;
    bool eof=false;
    if (ok&&output) {
        while (count<SC_OCR_MAX_REPLY+1) {
            DWORD got=0;
            DWORD room=(DWORD)(SC_OCR_MAX_REPLY+1-count);
            if (!ReadFile(pout,output+count,room,&got,NULL)) {
                eof=GetLastError()==ERROR_BROKEN_PIPE;break;
            }
            if (!got) {eof=true;break;}
            count+=got;
        }
    }
    sc_pipe_close(pout);
    if (!eof || count>SC_OCR_MAX_REPLY) sc_process_terminate(pid);
    bool expired;
    sc_exit_code exit=reap_process(h,pid,&expired);
    if (expired) r->translation_status=SC_OCR_TRANSLATION_TIMEOUT;
    else if (exit==4) r->translation_status=SC_OCR_TRANSLATION_UNSUPPORTED;
    else if (exit==3) r->translation_status=SC_OCR_NO_MODEL;
    else if (exit==0 && eof && count && count<=SC_OCR_MAX_REPLY &&
            sc_ocr_valid_utf8((const uint8_t *)output,count)) {
        output[count]='\0';
        r->translation=copy_string(output);
        if (r->translation) {
            r->translation_status=SC_OCR_TRANSLATED;
            SDL_LockMutex(h->lock);
            if (wanted(h,r->id)) cache_store(h,source,target,r->original,r->translation);
            SDL_UnlockMutex(h->lock);
        } else r->translation_status=SC_OCR_TRANSLATION_INVALID;
    } else r->translation_status=SC_OCR_TRANSLATION_INVALID;
    if (output) {erase(output,SC_OCR_MAX_REPLY+1);free(output);}
}

static void
run_job(struct sc_ocr_host *h,struct job *j) {
    struct sc_ocr_result result={.id=j->id,.status=SC_OCR_WORKER_EXIT,
        .translation_status=SC_OCR_NO_MODEL};
    char language_arg[sizeof(j->source)+12];
    SDL_snprintf(language_arg,sizeof(language_arg),"--language=%s",j->source);
    const char *argv[]={h->worker,language_arg,h->fixture,NULL};
    sc_pipe pin,pout;
    sc_pid pid;
    enum sc_process_result spawned=sc_process_execute_p(argv,&pid,
                            SC_PROCESS_NO_STDOUT|SC_PROCESS_NO_STDERR,
                            &pin,&pout,NULL);
    if (spawned!=SC_PROCESS_SUCCESS) {
        result.status=SC_OCR_UNAVAILABLE;
        job_clear(j); completed(h,&result); return;
    }
#ifdef SC_OCR_TEST
    bool allowed=register_process(h,pid,j->id,h->fixture?900:3000);
#else
    bool allowed=register_process(h,pid,j->id,3000);
#endif

    uint8_t header[SC_OCR_HEADER];
    uint32_t w=j->width,height=j->height;
    struct sc_ocr_identity id=j->id;
    char source[sizeof(j->source)],target[sizeof(j->target)];
    memcpy(source,j->source,sizeof(source));memcpy(target,j->target,sizeof(target));
    bool written=allowed && sc_ocr_make_request(header,id,w,height)
        && write_all(pin,header,sizeof(header))
        && write_all(pin,j->pixels,(size_t)w*height);
    sc_pipe_close(pin);
    job_clear(j); // no frame retained throughout inference
    bool decoded=false;
    ssize_t received = written ? sc_pipe_read_all(pout,(char *)header,sizeof(header)) : 0;
    if (received == (ssize_t)sizeof(header)) {
        uint32_t len=0;
        if (sc_ocr_reply_header(header,id,&len)) {
            uint8_t *payload=len?malloc(len):NULL;
            if ((!len || payload) && (!len || sc_pipe_read_all(pout,(char *)payload,len)==(ssize_t)len)) {
                decoded=sc_ocr_decode_reply(header,payload,len,id,w,height,&result);
            }
            if (payload) { erase(payload,len); free(payload); }
        }
    }
    sc_pipe_close(pout);
    // Malformed/short output must not keep a background process alive.
    if (!decoded) sc_process_terminate(pid);
    bool expired;
    sc_exit_code exit=reap_process(h,pid,&expired);
    if (expired || !decoded || exit!=0) {
        sc_ocr_result_destroy(&result);
        result.id=id;
        result.status=expired?SC_OCR_TIMEOUT:
                      decoded || received<=0 ? SC_OCR_WORKER_EXIT : SC_OCR_INVALID;
        result.translation_status=SC_OCR_NO_MODEL;
    }
    translate_result(h,&result,source,target);
    completed(h,&result);
}

static int SDLCALL
runner(void *userdata) {
    struct sc_ocr_host *h=userdata;
    for (;;) {
        SDL_LockMutex(h->lock);
        while (!h->stopping && !h->pending.pixels) SDL_WaitCondition(h->wake,h->lock);
        if (h->stopping) { SDL_UnlockMutex(h->lock); break; }
        struct job j=h->pending; memset(&h->pending,0,sizeof(h->pending));
        SDL_UnlockMutex(h->lock);
        run_job(h,&j);
    }
    return 0;
}

static struct sc_ocr_host *
create(const char *path,const char *fixture) {
    if (!path_ok(path)) return NULL;
    struct sc_ocr_host *h=calloc(1,sizeof(*h));
    if (!h) return NULL;
    h->worker=SDL_strdup(path); h->fixture=fixture?SDL_strdup(fixture):NULL;
    const char *python=SDL_getenv("SCRCPY_TRANSLATE_PYTHON"),
               *script=SDL_getenv("SCRCPY_TRANSLATE_SCRIPT"),
               *model=SDL_getenv("SCRCPY_TRANSLATE_MODEL"),
               *runtime=SDL_getenv("SCRCPY_TRANSLATE_RUNTIME");
    if (!fixture && path_ok(python) && local_path_ok(script,false)
            && local_path_ok(model,true) && local_path_ok(runtime,true)) {
        h->python=SDL_strdup(python);h->script=SDL_strdup(script);
        h->model=SDL_strdup(model);h->runtime=SDL_strdup(runtime);
        if (!h->python||!h->script||!h->model||!h->runtime) {
            SDL_free(h->python);h->python=NULL;
        }
    }

    h->lock=SDL_CreateMutex();
    h->wake=SDL_CreateCondition();
    if (!h->worker || (fixture&&!h->fixture) || !h->lock || !h->wake) goto fail;
    h->runner=SDL_CreateThread(runner,"ocr-worker",h);
    h->watchdog=SDL_CreateThread(watchdog,"ocr-deadline",h);
    if (!h->runner || !h->watchdog) goto fail;
    return h;
fail:
    sc_ocr_host_destroy(h);
    return NULL;
}

struct sc_ocr_host *
sc_ocr_host_create(const char *path) { return create(path,NULL); }

#ifdef SC_OCR_TEST
struct sc_ocr_host *
sc_ocr_host_create_fixture(const char *path,const char *mode) {
    if (!mode || (strcmp(mode,"--fixture") && strcmp(mode,"--fixture-timeout")
            && strcmp(mode,"--fixture-malformed") && strcmp(mode,"--fixture-exit")))
        return NULL;
    return create(path,mode);
}
#endif

bool
sc_ocr_host_submit(struct sc_ocr_host *h,struct sc_ocr_identity id,
                   uint8_t *pixels,uint32_t width,uint32_t height) {
    return sc_ocr_host_submit_languages(h,id,pixels,width,height,"en-US","vi");
}

bool
sc_ocr_host_submit_languages(struct sc_ocr_host *h,struct sc_ocr_identity id,
                   uint8_t *pixels,uint32_t width,uint32_t height,
                   const char *source,const char *target) {
    if (!h || !pixels || !sc_ocr_id_valid(id) || !width || !height
            || width>SC_OCR_MAX_WIDTH || height>SC_OCR_MAX_HEIGHT
            || !valid_languages(source,target)) return false;
    SDL_LockMutex(h->lock);
    if (h->stopping) { SDL_UnlockMutex(h->lock); return false; }
    job_clear(&h->pending);
    sc_ocr_result_destroy(&h->result);
    h->has_result=false;
    h->wanted=id; h->wanted_valid=true;
    h->pending=(struct job){.id=id,.pixels=pixels,.width=width,.height=height};
    memcpy(h->pending.source,source,strlen(source)+1);
    memcpy(h->pending.target,target,strlen(target)+1);
    SDL_BroadcastCondition(h->wake);
    SDL_UnlockMutex(h->lock);
    return true;
}

void
sc_ocr_host_cancel(struct sc_ocr_host *h) {
    if (!h) return;
    SDL_LockMutex(h->lock);
    h->wanted_valid=h->has_result=false;
    job_clear(&h->pending); sc_ocr_result_destroy(&h->result);cache_clear(h);
    if (h->pid) sc_process_terminate(h->pid);
    SDL_BroadcastCondition(h->wake);
    SDL_UnlockMutex(h->lock);
}

bool
sc_ocr_host_take_result(struct sc_ocr_host *h,struct sc_ocr_result *out) {
    if (!h || !out) return false;
    SDL_LockMutex(h->lock);
    bool got=h->has_result;
    if (got) { *out=h->result; memset(&h->result,0,sizeof(h->result)); h->has_result=false; }
    SDL_UnlockMutex(h->lock);
    return got;
}

void
sc_ocr_host_destroy(struct sc_ocr_host *h) {
    if (!h) return;
    if (h->lock && h->wake) {
        SDL_LockMutex(h->lock);
        h->stopping=true; h->wanted_valid=false;
        if (h->pid) sc_process_terminate(h->pid);
        SDL_BroadcastCondition(h->wake);
        SDL_UnlockMutex(h->lock);
    }
    if (h->runner) SDL_WaitThread(h->runner,NULL);
    if (h->watchdog) SDL_WaitThread(h->watchdog,NULL);
    job_clear(&h->pending); sc_ocr_result_destroy(&h->result);
    if (h->wake) SDL_DestroyCondition(h->wake);
    if (h->lock) SDL_DestroyMutex(h->lock);
    cache_clear(h);
    SDL_free(h->worker); SDL_free(h->fixture);
    SDL_free(h->python);SDL_free(h->script);SDL_free(h->runtime);SDL_free(h->model);
    free(h);
}
#else
struct sc_ocr_host *sc_ocr_host_create(const char *p) { (void)p; return NULL; }
bool sc_ocr_host_submit(struct sc_ocr_host *h,struct sc_ocr_identity id,uint8_t *p,uint32_t w,uint32_t height) { (void)h;(void)id;(void)p;(void)w;(void)height;return false; }
bool sc_ocr_host_submit_languages(struct sc_ocr_host *h,struct sc_ocr_identity id,uint8_t *p,uint32_t w,uint32_t height,const char *source,const char *target) { (void)source;(void)target;return sc_ocr_host_submit(h,id,p,w,height); }
void sc_ocr_host_cancel(struct sc_ocr_host *h) { (void)h; }
bool sc_ocr_host_take_result(struct sc_ocr_host *h,struct sc_ocr_result *r) { (void)h;(void)r;return false; }
void sc_ocr_host_destroy(struct sc_ocr_host *h) { (void)h; }
#endif
