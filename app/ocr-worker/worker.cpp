// Local, deliberately one-shot OCR1 worker. Only private binary stdin/stdout;
// no image, text, clipboard, logs, downloads or remote service. Test modes
// require an explicit command-line argument and never run as a fallback.
#include "../src/ocr/protocol.h"
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Globalization.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Media.Ocr.h>
#include <winrt/Windows.Security.Cryptography.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace {
using winrt::Windows::Globalization::Language;
using winrt::Windows::Graphics::Imaging::BitmapPixelFormat;
using winrt::Windows::Graphics::Imaging::SoftwareBitmap;
using winrt::Windows::Media::Ocr::OcrEngine;
using winrt::Windows::Security::Cryptography::CryptographicBuffer;

constexpr size_t header_size = SC_OCR_HEADER, line_header_size = SC_OCR_LINE_HEADER;
constexpr uint32_t max_width = SC_OCR_MAX_WIDTH, max_height = SC_OCR_MAX_HEIGHT, max_pixels = SC_OCR_MAX_PIXELS;
constexpr uint32_t max_lines = SC_OCR_MAX_LINES, max_reply = SC_OCR_MAX_REPLY;
constexpr uint32_t confidence_unavailable = std::numeric_limits<uint32_t>::max();

enum class Status : uint32_t {
    ok = SC_OCR_OK, no_text = SC_OCR_NO_TEXT, unavailable = SC_OCR_UNAVAILABLE,
    invalid = SC_OCR_INVALID, unsupported = SC_OCR_UNSUPPORTED
};
enum class Translation : uint32_t {
    no_text = SC_OCR_TRANSLATION_EMPTY, no_model = SC_OCR_NO_MODEL, invalid = SC_OCR_TRANSLATION_INVALID
};
enum class Mode { production, fixture, fixture_timeout, fixture_malformed, fixture_exit };

using Header = std::array<uint8_t,header_size>;
struct Request {
    uint32_t width=0, height=0, stride=0, length=0;
    std::array<uint64_t,4> ids{};
};

uint64_t read_le(const uint8_t *bytes, unsigned count) {
    uint64_t value=0;
    for (unsigned i=0;i<count;++i) value |= uint64_t(bytes[i])<<(8*i);
    return value;
}
void write_le(uint8_t *bytes, uint64_t value,unsigned count) {
    for (unsigned i=0;i<count;++i) bytes[i]=static_cast<uint8_t>(value>>(8*i));
}
bool read_exact(void *dst,size_t length) {
    auto *p=static_cast<uint8_t*>(dst);
    while(length) {
        const size_t n=std::fread(p,1,length,stdin);
        if (!n) return false;
        p+=n; length-=n;
    }
    return true;
}
bool write_exact(const void *src,size_t length) {
    const auto *p=static_cast<const uint8_t*>(src);
    while(length) {
        const auto n=std::fwrite(p,1,length,stdout);
        if (!n) return false;
        p+=n; length-=n;
    }
    return true;
}
bool envelope(const Header &h,Request &req) {
    if (h[0]!='O' || h[1]!='C' || h[2]!='R' || h[3]!='1' ||
        read_le(h.data()+4,2)!=1 || read_le(h.data()+6,2)!=1 ||
        read_le(h.data()+8,4)!=header_size) return false;
    for(size_t i=0;i<req.ids.size();++i) {
        req.ids[i]=read_le(h.data()+32+i*8,8);
        if (!req.ids[i]) return false;
    }
    return true;
}
bool dimensions(const Header &h,Request &req) {
    req.width=static_cast<uint32_t>(read_le(h.data()+12,4));
    req.height=static_cast<uint32_t>(read_le(h.data()+16,4));
    req.stride=static_cast<uint32_t>(read_le(h.data()+20,4));
    req.length=static_cast<uint32_t>(read_le(h.data()+28,4));
    return req.width>0 && req.width<=max_width && req.height>0 && req.height<=max_height &&
           req.stride==req.width && read_le(h.data()+24,4)==SC_OCR_GRAY8 &&
           req.length==uint64_t(req.stride)*req.height && req.length<=max_pixels;
}

struct Reply {
    Status status=Status::no_text;
    Translation translation=Translation::no_text;
    uint32_t lines=0;
    std::vector<uint8_t> payload;
    static Reply error(Status status) {
        Reply r;
        r.status=status;
        r.translation=status==Status::invalid ? Translation::invalid : Translation::no_model;
        return r;
    }
    bool append(uint32_t x,uint32_t y,uint32_t w,uint32_t h,const std::string &text) {
        if (!w || !h || text.empty() || text.find('\0')!=std::string::npos ||
            lines>=max_lines || text.size()>max_reply-line_header_size ||
            payload.size()>max_reply-line_header_size-text.size()) return false;
        const size_t offset=payload.size();
        payload.resize(offset+line_header_size);
        auto *p=payload.data()+offset;
        write_le(p,x,4); write_le(p+4,y,4); write_le(p+8,w,4); write_le(p+12,h,4);
        write_le(p+16,text.size(),4); write_le(p+20,0,4);
        write_le(p+24,confidence_unavailable,4);
        payload.insert(payload.end(),text.begin(),text.end());
        ++lines;
        status=Status::ok;
        translation=Translation::no_model; // Translation is a separate optional local stage.
        return true;
    }
};
bool send(const Request &req,const Reply &reply) {
    Header h{};
    h[0]='O'; h[1]='C'; h[2]='R'; h[3]='1';
    write_le(h.data()+4,1,2); write_le(h.data()+6,2,2); write_le(h.data()+8,header_size,4);
    write_le(h.data()+12,static_cast<uint32_t>(reply.status),4);
    write_le(h.data()+16,static_cast<uint32_t>(reply.translation),4);
    write_le(h.data()+20,reply.lines,4);
    write_le(h.data()+24,reply.payload.size(),4);
    for(size_t i=0;i<req.ids.size();++i) write_le(h.data()+32+i*8,req.ids[i],8);
    return write_exact(h.data(),h.size()) &&
           (reply.payload.empty() || write_exact(reply.payload.data(),reply.payload.size())) &&
           std::fflush(stdout)==0;
}

std::string utf8_nfc(const winrt::hstring &text) {
    // Refuse malformed UTF16 / embedded NUL. Normalize valid source text to
    // NFC without changing case, whitespace, URLs, numbers or identifiers.
    if (text.empty() || text.size()>32768) return {};
    const int input_len=static_cast<int>(text.size());
    const wchar_t *input=text.c_str();
    for(int i=0;i<input_len;++i) if (!input[i]) return {};
    const int needed=NormalizeString(NormalizationC,input,input_len,nullptr,0);
    if (needed<=0 || needed>65536) return {};
    std::wstring nfc(static_cast<size_t>(needed),L'\0');
    const int n=NormalizeString(NormalizationC,input,input_len,nfc.data(),needed);
    if (n<=0 || n>needed) return {};
    const int bytes=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,nfc.data(),n,
                                         nullptr,0,nullptr,nullptr);
    if (bytes<=0 || bytes>static_cast<int>(max_reply)) return {};
    std::string result(static_cast<size_t>(bytes),'\0');
    if (WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,nfc.data(),n,result.data(),bytes,
                             nullptr,nullptr)!=bytes) return {};
    return result;
}
bool ascii_alpha(char c) {
    return (c>='a'&&c<='z')||(c>='A'&&c<='Z');
}
bool ascii_digit(char c) { return c>='0'&&c<='9'; }
bool safe_language_tag(std::string_view text) {
    return !text.empty() && text.size()<=63 && std::all_of(text.begin(),text.end(),[](char c) {
        return ascii_alpha(c)||ascii_digit(c)||c=='-';
    });
}

std::vector<std::string_view> split_tag(std::string_view tag) {
    std::vector<std::string_view> parts;
    for (;;) {
        const auto dash=tag.find('-');
        parts.push_back(tag.substr(0,dash));
        if (dash==std::string_view::npos) break;
        tag.remove_prefix(dash+1);
    }
    return parts;
}

bool valid_language_tag(std::string_view tag) {
    if (!safe_language_tag(tag)) return false;
    const auto parts=split_tag(tag);
    const auto primary=parts[0];
    const auto letters=[](std::string_view value) {
        return std::all_of(value.begin(),value.end(),ascii_alpha);
    };
    const auto digits=[](std::string_view value) {
        return std::all_of(value.begin(),value.end(),ascii_digit);
    };
    // Language[-Script][-Region][-Variant...] subset of BCP 47. Extension
    // and private-use tags are not OCR engine choices. In particular "auto",
    // separators other than '-', and empty subtags are never accepted.
    if ((primary.size()!=2 && primary.size()!=3) || !letters(primary)) return false;
    size_t i=1;
    if (i<parts.size() && parts[i].size()==4 && letters(parts[i])) ++i;
    if (i<parts.size() && ((parts[i].size()==2 && letters(parts[i])) ||
                         (parts[i].size()==3 && digits(parts[i])))) ++i;
    for (;i<parts.size();++i) {
        const auto part=parts[i];
        if (!(part.size()>=5 && part.size()<=8) &&
                !(part.size()==4 && ascii_digit(part[0]))) return false;
    }
    return true;
}

std::string lower_ascii(std::string_view tag) {
    std::string result(tag);
    for (char &c:result) if (c>='A' && c<='Z') c=static_cast<char>(c-'A'+'a');
    return result;
}
std::string_view primary_tag(std::string_view tag) {
    return tag.substr(0,tag.find('-'));
}
std::string_view script_tag(std::string_view tag) {
    const auto dash=tag.find('-');
    if (dash==std::string_view::npos) return {};
    tag.remove_prefix(dash+1);
    const auto part=tag.substr(0,tag.find('-'));
    if (part.size()==4 && std::all_of(part.begin(),part.end(),ascii_alpha)) return part;
    return {};
}

struct AvailableLanguage {
    std::string tag, folded;
    Language language{nullptr};
};
std::vector<AvailableLanguage> installed_languages() {
    std::vector<AvailableLanguage> languages;
    for (const auto &language:OcrEngine::AvailableRecognizerLanguages()) {
        auto tag=winrt::to_string(language.LanguageTag());
        if (!safe_language_tag(tag)) continue;
        languages.push_back({tag,lower_ascii(tag),language});
    }
    std::sort(languages.begin(),languages.end(),[](const auto &a,const auto &b) {
        return a.folded<b.folded;
    });
    return languages;
}

struct SelectedEngine {
    OcrEngine engine{nullptr};
    std::string actual;
};
SelectedEngine select_engine(std::string_view requested, const std::vector<AvailableLanguage> &installed) {
    const std::string folded=lower_ascii(requested);
    const auto primary=primary_tag(folded);
    const auto script=script_tag(folded);
    // Exact locale first, followed by other installed locales of the same
    // language. Never use the OS user-language fallback or infer a different
    // language. If an explicit script was requested, require that script.
    for (bool exact:{true,false}) {
        for (const auto &available:installed) {
            if ((available.folded==folded)!=exact ||
                    primary_tag(available.folded)!=primary ||
                    (!script.empty() && script_tag(available.folded)!=script)) continue;
            try {
                if (!OcrEngine::IsLanguageSupported(available.language)) continue;
                auto engine=OcrEngine::TryCreateFromLanguage(available.language);
                if (!engine) continue;
                auto actual=winrt::to_string(engine.RecognizerLanguage().LanguageTag());
                // Verify actual engine identity instead of assuming WinRT
                // honored the requested installed tag.
                if (!safe_language_tag(actual) || lower_ascii(actual)!=available.folded) continue;
                return {engine,actual};
            } catch (...) {
                // One broken language pack is not a reason to switch language.
                // The next candidate, if any, obeys the same primary/script.
            }
        }
    }
    return {};
}

Reply recognize(const Request &req,std::vector<uint8_t> &pixels,std::string_view language) {
    const auto selected=select_engine(language,installed_languages());
    const auto &engine=selected.engine;
    if (!engine) return Reply::error(Status::unavailable);
    if (req.width>OcrEngine::MaxImageDimension() || req.height>OcrEngine::MaxImageDimension())
        return Reply::error(Status::unsupported);
    auto buffer=CryptographicBuffer::CreateFromByteArray(winrt::array_view<const uint8_t>(pixels));
    // WinRT copies the input and works on the local installed OCR engine.
    const auto bitmap=SoftwareBitmap::CreateCopyFromBuffer(buffer,BitmapPixelFormat::Gray8,
        static_cast<int32_t>(req.width),static_cast<int32_t>(req.height));
    SecureZeroMemory(pixels.data(),pixels.size());
    const auto result=engine.RecognizeAsync(bitmap).get();
    Reply reply;
    for (const auto &line:result.Lines()) {
        const auto original=line.Text();
        if (original.empty()) continue;
        const auto text=utf8_nfc(original);
        if (text.empty()) return Reply::error(Status::invalid);
        bool any=false;
        double left=req.width,top=req.height,right=0,bottom=0;
        for(const auto &word:line.Words()) {
            const auto box=word.BoundingRect();
            const double x=box.X,y=box.Y,w=box.Width,h=box.Height;
            if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(w) ||
                !std::isfinite(h) || w<=0 || h<=0) return Reply::error(Status::invalid);
            left=std::min(left,x); top=std::min(top,y);
            right=std::max(right,x+w); bottom=std::max(bottom,y+h); any=true;
        }
        if (!any) return Reply::error(Status::invalid);
        left=std::clamp(std::floor(left),0.0,double(req.width));
        top=std::clamp(std::floor(top),0.0,double(req.height));
        right=std::clamp(std::ceil(right),0.0,double(req.width));
        bottom=std::clamp(std::ceil(bottom),0.0,double(req.height));
        if (right<=left || bottom<=top) return Reply::error(Status::invalid);
        if (!reply.append(static_cast<uint32_t>(left),static_cast<uint32_t>(top),
                          static_cast<uint32_t>(right-left),static_cast<uint32_t>(bottom-top),text))
            return Reply::error(Status::unsupported); // no silent truncation of recognized text
    }
    bitmap.Close();
    return reply;
}

int probe(const std::string &requested) {
    // Diagnostic prints ONLY installed language identifiers and engine/API
    // capability; Windows does not publish a separate OCR model version.
    const auto installed=installed_languages();
    const auto selected=select_engine(requested,installed);
    const auto &engine=selected.engine;
    std::printf("{\"api\":\"Windows.Media.Ocr\",\"worker_protocol\":1,\"engine_version\":null,"
                "\"requested_language\":\"%s\",\"available\":%s,\"actual_language\":",
                requested.c_str(),engine?"true":"false");
    if (engine) std::printf("\"%s\"",selected.actual.c_str());
    else std::printf("null");
    std::printf(",\"language_fallback\":%s,\"max_image_dimension\":%u,"
                "\"translation_available\":false,\"installed_languages\":[",
                engine && lower_ascii(selected.actual)!=lower_ascii(requested)?"true":"false",
                OcrEngine::MaxImageDimension());
    bool first=true;
    for (const auto &language:installed) {
        std::printf("%s\"%s\"",first?"":",",language.tag.c_str()); first=false;
    }
    std::puts("]}");
    return 0;
}
int list_languages() {
    // Launcher-friendly machine output, not OCR or a probe of any image.
    // Build the complete line before writing so overflow never emits a
    // truncated list that could be mistaken for installed capabilities.
    constexpr size_t max_line=2048;
    std::string line;
    for (const auto &language:installed_languages()) {
        const size_t separator=line.empty()?0:1;
        if (line.size()+separator+language.tag.size()+1>max_line) return 3;
        if (separator) line.push_back(';');
        line+=language.tag;
    }
    line.push_back('\n');
    return write_exact(line.data(),line.size()) && std::fflush(stdout)==0 ? 0:3;
}
} // namespace

int main(int argc,char **argv) {
    if (_setmode(_fileno(stdin),_O_BINARY)==-1 || _setmode(_fileno(stdout),_O_BINARY)==-1)
        return 2;
    if (argc==2 && std::string_view(argv[1])=="--list-languages") {
        try {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
            const int code=list_languages();
            winrt::uninit_apartment();
            return code;
        } catch (...) { return 3; }
    }
    Mode mode=Mode::production;
    bool probing=false;
    bool language_set=false;
    std::string language="en-US";
    for (int i=1;i<argc;++i) {
        const std::string_view arg(argv[i]);
        if (arg.starts_with("--language=")) {
            const auto tag=arg.substr(std::string_view("--language=").size());
            if (language_set || !valid_language_tag(tag)) return 2;
            language.assign(tag);
            language_set=true;
        } else if (arg=="--probe") {
            if (probing || mode!=Mode::production) return 2;
            probing=true;
        } else {
            if (probing || mode!=Mode::production) return 2;
            if(arg=="--fixture") mode=Mode::fixture;
            else if(arg=="--fixture-timeout") mode=Mode::fixture_timeout;
            else if(arg=="--fixture-malformed") mode=Mode::fixture_malformed;
            else if(arg=="--fixture-exit") mode=Mode::fixture_exit;
            else return 2;
        }
    }
    if(probing) {
        try {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
            const int code=probe(language);
            winrt::uninit_apartment();
            return code;
        } catch (...) { return 3; }
    }
    Header h{}; Request req;
    if (!read_exact(h.data(),h.size()) || !envelope(h,req)) return 2;
    if (!dimensions(h,req)) return send(req,Reply::error(Status::invalid))?0:2;
    // Validation above bounds allocation to 518400 bytes before reading.
    try {
        std::vector<uint8_t> pixels(req.length);
        if(!read_exact(pixels.data(),pixels.size())) return send(req,Reply::error(Status::invalid))?0:2;
        if(mode!=Mode::production) {
            SecureZeroMemory(pixels.data(),pixels.size());
            switch(mode) {
            case Mode::fixture: {
                Reply reply;
                if (!reply.append(0,0,req.width,req.height,"SYNTHETIC OCR fixture"))
                    return 2;
                return send(req,reply)?0:2;
            }
            case Mode::fixture_timeout: Sleep(10000); return 7;
            case Mode::fixture_exit: return 7;
            case Mode::fixture_malformed: {
                // Header never used as a normal successful response.
                Header invalid{};
                invalid[0]='B'; invalid[1]='A'; invalid[2]='D'; invalid[3]='1';
                return write_exact(invalid.data(),invalid.size()) && std::fflush(stdout)==0 ? 0:2;
            }
            default: return 2;
            }
        }
        Reply reply;
        try {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
            try { reply=recognize(req,pixels,language); }
            catch (...) { reply=Reply::error(Status::unavailable); }
            winrt::uninit_apartment();
        } catch (...) { reply=Reply::error(Status::unavailable); }
        SecureZeroMemory(pixels.data(),pixels.size());
        return send(req,reply)?0:2;
    } catch (...) {
        return send(req,Reply::error(Status::unavailable))?0:2;
    }
}
