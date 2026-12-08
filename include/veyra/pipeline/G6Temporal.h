#pragma once
// CPU sees only the capture tag. Payloads remain on the GPU.
#include <array>
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <cmath>
#include <optional>
#include <utility>

namespace veyra::pipeline::g6 {
constexpr uint32_t magic=0x37443647, width=3840, height=2160;
enum Kind : uint32_t { Normal=0, Color=1, Data=2, Single=3 };
struct Tag { uint32_t kind=0, id=0; std::array<uint32_t,12> metadata{}; std::array<uint32_t,16> identity{}; bool operator==(const Tag&) const = default; };
inline uint32_t crc32(const uint8_t* bytes,unsigned size) {
    uint32_t c=~0u;
    while(size--){c^=*bytes++;for(unsigned j=0;j<8;++j)c=(c>>1)^(0xedb88320u&(0u-(c&1)));}
    return ~c;
}
inline std::optional<Tag> readTag(const uint8_t* y,int pitch,unsigned w,unsigned h,bool bgr=false) {
    if(!y||w!=width||h!=height||std::abs(int64_t(pitch))<int64_t(width*(bgr?3:2)))return {};
    std::array<std::optional<Tag>,3> tags;
    for(unsigned copy=0;copy<3;++copy){
        float bits[1024],lo=0,hi=0;unsigned nl=0,nh=0;
        for(unsigned b=0;b<1024;++b){
            unsigned sum=0;
            for(unsigned dy=0;dy<2;++dy)for(unsigned dx=0;dx<2;++dx){
                const auto* pixel=y+ptrdiff_t(2156+(b/512)*2+dy)*pitch+(copy*1024+(b%512)*2+dx)*(bgr?3:2);
                if(bgr)sum+=unsigned(pixel[1])*4; // Grayscale tag; use G in either RGB order.
                else {uint16_t code;std::memcpy(&code,pixel,2);sum+=code>>6;}
            }
            bits[b]=sum*.25f;
            if(b<32&&b!=24&&b!=25&&b!=26&&b!=27){if((magic>>b)&1){hi+=bits[b];++nh;}else{lo+=bits[b];++nl;}}
        }
        lo/=nl;hi/=nh;if(hi-lo<32)continue;
        uint8_t bytes[128]={};bool valid=true;
        for(unsigned b=0;b<1024;++b){
            const bool one=bits[b]>(lo+hi)*.5f;
            valid&=std::abs(bits[b]-(one?hi:lo))<=(hi-lo)*.25f;
            bytes[b/8]|=uint8_t(one)<<(b&7);
        }
        uint32_t words[32];std::memcpy(words,bytes,128);
        if(valid&&((words[0]==magic&&(words[1]==7||(!bgr&&(words[1]==0x107||words[1]==0x207))))||
                   (bgr&&words[0]==0x38443647&&words[1]==0x308))&&crc32(bytes,124)==words[31])
            { Tag t{words[1]>>8,words[2]};std::memcpy(t.metadata.data(),words+3,48);std::memcpy(t.identity.data(),words+15,64);tags[copy]=t; }
    }
    for(unsigned i=0;i<3;++i)for(unsigned j=i+1;j<3;++j)if(tags[i]&&tags[i]==tags[j])return tags[i];
    return {};
}

struct OrientedTag {
    std::optional<Tag> tag;
    bool flipRows=false;
};
inline OrientedTag readOrientedTag(const uint8_t* data,unsigned stride,unsigned w,unsigned h,
                                  bool bgr,bool layoutBottomUp,bool preferredFlipRows) {
    if(!data||w!=width||h!=height||stride<w*(bgr?3u:2u)||stride>0x7fffffffu)
        return {{},preferredFlipRows};
    for(const bool flipRows:{preferredFlipRows,!preferredFlipRows}){
        const bool bottomUp=layoutBottomUp!=flipRows;
        const auto* base=data+(bottomUp?size_t(h-1)*stride:0);
        if(auto tag=readTag(base,bottomUp?-int(stride):int(stride),w,h,bgr))
            return {std::move(tag),flipRows};
    }
    return {{},preferredFlipRows};
}

// Owner may use shared AVFrames or IDs in tests. No wall-clock guessing of pair IDs.
template<class Frame> class Pairer {
    struct Entry { bool used=false;uint32_t id=0;Frame color{},data{};int64_t ct=0,dt=0,order=0;std::array<uint32_t,12> metadata{};std::array<uint32_t,16> identity{}; };
    std::array<Entry,3> pending_{};
    std::optional<uint32_t> completed_;
    int64_t serial_=0;
    bool locked_=false;
    unsigned missing_=0;
    uint64_t session_=0;
    bool single_=false;
public:
    struct Result { Frame color{},data{};uint32_t id=0;int64_t stamp=0;bool normal=false;std::array<uint32_t,12> metadata{};std::array<uint32_t,16> identity{}; };
    bool locked() const { return locked_; }
    void reset(){pending_={};completed_.reset();locked_=false;serial_=0;missing_=0;session_=0;single_=false;}
    std::optional<Result> push(std::optional<Tag> tag,Frame frame,int64_t stamp100ns) {
        if(!tag){
            // A damaged tag must not flash a data carrier on screen. Three
            // consecutive missing tags leave transport mode (50 ms at 60 Hz),
            // including system menus which cannot emit our explicit Normal tag.
            if(locked_&&++missing_<3)return {};
            reset();return Result{std::move(frame),{},0,stamp100ns,true};
        }
        missing_=0;
        if(tag->kind==Normal){reset();return Result{std::move(frame),{},0,stamp100ns,true};}
        if(tag->kind!=Color&&tag->kind!=Data&&tag->kind!=Single)return {};
        const uint64_t session=uint64_t(tag->identity[1])|(uint64_t(tag->identity[2])<<32);
        if(!session)return {};
        const bool single=tag->kind==Single;
        if(session_!=session||single_!=single){reset();session_=session;single_=single;}
        locked_=true;
        if(completed_&&uint32_t(tag->id-*completed_)>=0x80000000u)return {};
        if(completed_&&tag->id==*completed_)return {};
        if(single){completed_=tag->id;return Result{std::move(frame),{},tag->id,stamp100ns,false,tag->metadata,tag->identity};}
        Entry* slot=nullptr;
        for(auto& p:pending_)if(p.used&&p.id==tag->id)slot=&p;
        if(!slot){
            for(auto& p:pending_)if(!p.used){slot=&p;break;}
            if(!slot){slot=&pending_[0];for(auto& p:pending_)if(p.order<slot->order)slot=&p;}
            *slot={};slot->used=true;slot->id=tag->id;slot->order=++serial_;slot->metadata=tag->metadata;slot->identity=tag->identity;
        }
        if(slot->metadata!=tag->metadata||slot->identity!=tag->identity){*slot={};return {};}
        if(tag->kind==Color){if(!slot->color){slot->color=std::move(frame);slot->ct=stamp100ns;}}
        else if(!slot->data){slot->data=std::move(frame);slot->dt=stamp100ns;}
        if(!slot->color||!slot->data)return {};
        if(std::abs(slot->ct-slot->dt)>1000000){*slot={};return {};}
        Result result{std::move(slot->color),std::move(slot->data),tag->id,
            slot->ct>slot->dt?slot->ct:slot->dt,false,slot->metadata,slot->identity};
        completed_=tag->id;
        for(auto& p:pending_)if(p.used&&(p.id==tag->id||uint32_t(p.id-tag->id)>=0x80000000u))p={};
        return result;
    }
};
}
