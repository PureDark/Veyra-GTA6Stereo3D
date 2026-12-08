#pragma once
#include "veyra/pipeline/G6Temporal.h"
#include "veyra/pipeline/CaptureUploadFrame.h"
#include <memory>
#include <vector>

namespace veyra::pipeline::g6 {
using FramePtr=std::shared_ptr<AVFrame>;
inline FramePtr own(AVFrame* frame){return FramePtr(frame,[](AVFrame* p){av_frame_free(&p);});}
// Dedicated bounded pool: legacy mailbox slots can be overwritten at the next
// callback, so merely cloning them does NOT preserve a Color/Data pair.
class Capture {
    std::vector<FramePtr> pool_;
    AVPixelFormat format_=AV_PIX_FMT_P010;
    Pairer<FramePtr> pairer_;
public:
    bool locked() const { return pairer_.locked(); }
    void reset(){pairer_.reset();pool_.clear();}
    template<class Writer>
    std::optional<Pairer<FramePtr>::Result> push(std::optional<Tag> tag,int64_t stamp,ID3D12Device* device,Writer writer,AVPixelFormat format=AV_PIX_FMT_P010){
        if(format!=AV_PIX_FMT_P010&&format!=AV_PIX_FMT_BGR24)return {};
        if(format_!=format){reset();format_=format;}
        if(!device)return {};
        AVFrame* available=nullptr;
        for(auto& frame:pool_){
            auto* p=captureUploadFrame(frame.get());
            if(av_buffer_get_ref_count(frame->buf[0])==1&&!p->gpuBusy()){available=frame.get();break;}
        }
        if(!available&&pool_.size()<12){auto frame=own(allocCaptureUploadFrame(device,format_,width,height));if(frame){available=frame.get();pool_.push_back(std::move(frame));}}
        if(!available)return {}; // Backpressure drops a sample, never overwrites an in-flight pair.
        auto* p=captureUploadFrame(available);p->g6Data.reset();p->g6Pair=false;p->g6Single=false;p->g6PairId=0;p->g6FrameInfo={};p->g6Identity={};p->g6Marker=tag.has_value();
        if(!writer(*available))return {};
        auto retained=own(av_frame_clone(available));if(!retained)return {};
        auto result=pairer_.push(tag,std::move(retained),stamp);
        if(result&&!result->normal){auto* color=captureUploadFrame(result->color.get());color->g6Data=result->data;color->g6Pair=true;color->g6Single=tag&&tag->kind==Single;color->g6PairId=result->id;color->g6FrameInfo=result->metadata;color->g6Identity=result->identity;}
        return result;
    }
};
}
