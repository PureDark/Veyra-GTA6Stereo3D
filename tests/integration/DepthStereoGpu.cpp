#include "veyra/engine/DepthStereo.h"
#include "veyra/pipeline/GpuPassUtils.h"
#include "veyra/gfx/CommandSlotRing.h"
#include <winrt/base.h>
#include <iostream>
#include <chrono>
#include <algorithm>
#include <cmath>
#include <numbers>
#include <string_view>

using Microsoft::WRL::ComPtr;
using namespace veyra;
void check(bool ok,const char* reason) { if (!ok) throw std::runtime_error(reason); }
int wmain(int argc,wchar_t** argv) try {
    const bool moving=argc==4 && std::wstring_view(argv[3])==L"--edge-motion";
    const bool planes=(argc==4 || argc==7) && std::wstring_view(argv[3])==L"--metric-planes";
    if (!planes && !moving && argc!=3) { std::cerr<<"usage: veyra_depth_stereo_tests MODEL_DIRECTORY MODEL_INDEX [--edge-motion|--metric-planes]\n"; return 2; }
    winrt::init_apartment();
    ComPtr<ID3D12Device> device;
    winrt::check_hresult(D3D12CreateDevice(nullptr,D3D_FEATURE_LEVEL_12_0,IID_PPV_ARGS(&device)));
    D3D12_COMMAND_QUEUE_DESC q{}; ComPtr<ID3D12CommandQueue> queue;
    winrt::check_hresult(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
    ComPtr<ID3D12Fence> fence;
    winrt::check_hresult(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
    gfx::CommandSlotRing ring; Status status{}; winrt::handle event{CreateEventW(nullptr,FALSE,FALSE,nullptr)};
    check(ring.initialize(device.Get(),queue.Get(),fence.Get(),event.get(),3,status),"ring");
    constexpr unsigned w=640,h=360;
    const auto fmt=DXGI_FORMAT_R8G8B8A8_UNORM;
    auto image=pipeline::makeTexture(device.Get(),w,h,fmt,false);
    auto desc=image->GetDesc(); desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    D3D12_HEAP_PROPERTIES hp{}; hp.Type=D3D12_HEAP_TYPE_DEFAULT;
    ComPtr<ID3D12Resource> target;
    winrt::check_hresult(device->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&target)));
    D3D12_DESCRIPTOR_HEAP_DESC hd{}; hd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV; hd.NumDescriptors=1;
    ComPtr<ID3D12DescriptorHeap> rtvs; winrt::check_hresult(device->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&rtvs)));
    auto rtv=rtvs->GetCPUDescriptorHandleForHeapStart(); device->CreateRenderTargetView(target.Get(),nullptr,rtv);
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{}; UINT64 size{};
    device->GetCopyableFootprints(&desc,0,1,0,&footprint,nullptr,nullptr,&size);
    auto upload=pipeline::makeUploadBuffer(device.Get(),size);
    auto bd=upload->GetDesc(); hp.Type=D3D12_HEAP_TYPE_READBACK;
    ComPtr<ID3D12Resource> read;
    winrt::check_hresult(device->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&bd,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&read)));
    D3D12_TEXTURE_COPY_LOCATION staging{upload.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT}; staging.PlacedFootprint=footprint;
    D3D12_TEXTURE_COPY_LOCATION src{image.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    D3D12_TEXTURE_COPY_LOCATION dst{target.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    D3D12_TEXTURE_COPY_LOCATION downloaded=staging; downloaded.pResource=read.Get();
    uint8_t* pixels=nullptr;
    uint32_t slot{}; auto acquire=[&] { auto* l=ring.acquireNext(slot,status); check(l,"acquire"); return l; };
    auto submit=[&] { check(ring.submitAndSignal(slot),"submit"); };
    engine::DepthStereo stereo;
    engine::StereoSettings settings{1,unsigned(std::stoul(argv[2])),0,50};
    const double expectedFov=planes && argc==7 ? std::stod(argv[4]) : 90.0;
    const bool singlePlane=planes && argc==7 && std::wstring_view(argv[6])==L"single";
    if (planes && argc==7 && std::wstring_view(argv[5])!=L"auto") {
        settings.autoMogeFov=false;
        settings.horizontalFov=std::stoul(argv[5]);
    }
    stereo.open(device.Get(),queue.Get(),nullptr,argv[1],w,h,fmt,settings);
    double previous[2][2][20]{}, velocity[2][2][20]{}, acceleration=0;
    unsigned observations=0;
    constexpr unsigned motionFrames=48;
    std::vector<uint8_t> cutResult, flatReference;
    for (unsigned frame=0; frame<(moving?motionFrames+2:4u); ++frame) {
        const bool flat=!moving && frame==2;
        const bool cut=frame>=motionFrames;
        const bool reset=frame==0 || frame==motionFrames+1;
        const unsigned strength=(moving || frame>0) ? 40u : 0u;
        winrt::check_hresult(upload->Map(0,nullptr,reinterpret_cast<void**>(&pixels)));
        for (unsigned y=0;y<h;++y) for (unsigned x=0;x<w;++x) {
            auto* c=pixels+footprint.Footprint.RowPitch*y+4*x;
            const double center=300.0+0.35*std::min(frame,motionFrames)+0.12*(int(y)-180);
            const double radius=75.0+15.0*std::cos((int(y)-200)/45.0);
            const double alpha=moving ? std::clamp(radius+0.5-std::abs(x-center),0.0,1.0)*(y>50 && y<330)
                                      : double(x>w/3 && x<2*w/3 && y>h/3);
            const unsigned bg[]={moving?40u:x/4,moving?85u:y/2,60u+((x/16)%2)*100u};
            const unsigned fg[]={230,40,50};
            for (unsigned k=0;k<3;++k) c[k]=uint8_t(std::lround(bg[k]*(1-alpha)+fg[k]*alpha));
            if (cut) for (unsigned k=0;k<3;++k) c[k]=255-c[k];
            c[3]=255;
        }
        upload->Unmap(0,nullptr);
        auto* list=acquire();
        pipeline::StateTracker initial;
        initial.transition(list,image.Get(),D3D12_RESOURCE_STATE_COPY_DEST);
        list->CopyTextureRegion(&src,0,0,0,&staging,nullptr);
        initial.transition(list,image.Get(),D3D12_RESOURCE_STATE_COMMON);
        submit();
        settings.strength=strength;
        const auto start=std::chrono::steady_clock::now();
        list=acquire();
        if (flat) {
            // Mirror the presenter: its original-view blit has populated the target.
            pipeline::StateTracker original;
            original.transition(list,image.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE);
            original.transition(list,target.Get(),D3D12_RESOURCE_STATE_COPY_DEST);
            list->CopyResource(target.Get(),image.Get());
            original.transition(list,image.Get(),D3D12_RESOURCE_STATE_COMMON);
            original.transition(list,target.Get(),D3D12_RESOURCE_STATE_COMMON);
            stereo.recordFlatPair(list,target.Get(),rtv);
        } else {
            stereo.recordInput(list,image.Get(),0,reset); submit();
            stereo.evaluate();
            list=acquire(); stereo.recordPair(list,target.Get(),rtv,settings,reset);
        }
        pipeline::StateTracker state;
        state.transition(list,target.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->CopyTextureRegion(&downloaded,0,0,0,&dst,nullptr);
        state.transition(list,target.Get(),D3D12_RESOURCE_STATE_COMMON); submit();
        check(ring.drainQueue(),"drain");
        const auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        winrt::check_hresult(read->Map(0,nullptr,reinterpret_cast<void**>(&pixels)));
        unsigned differences=0, lit=0;
        for (unsigned y=0;y<h;++y) for (unsigned x=0;x<w/2;++x) {
            auto* left=pixels+y*footprint.Footprint.RowPitch+x*4;
            differences+=memcmp(left,left+w*2,3)!=0;
            lit+=left[0]+left[1]+left[2]>0;
        }
        if (cut) {
            // Both frames have identical input. The first triggers scene-cut detection,
            // the second forces reset. Any leftover depth or model history changes RGB.
            if (frame==motionFrames) cutResult.resize(w*h*4);
            for (unsigned y=0;y<h;++y) {
                auto* saved=cutResult.data()+y*w*4;
                auto* row=pixels+y*footprint.Footprint.RowPitch;
                if (frame==motionFrames) std::memcpy(saved,row,w*4);
                else check(std::memcmp(saved,row,w*4)==0,"scene cut retained history");
            }
        } else if (moving) {
            for (int eye=0;eye<2;++eye) for (int row=0;row<20;++row) {
                auto red=[&](int x) { return pixels[(145+row*5)*footprint.Footprint.RowPitch+4*(eye*w/2+x)]; };
                for (int side=0;side<2;++side) {
                    int x=side?219:70, step=side?-1:1;
                    while (red(x)<135 && x!=150) x+=step;
                    check(red(x)>=135 && red(x-step)<135,"missing silhouette edge");
                    double edge=x-step+step*(135.-red(x-step))/(red(x)-red(x-step));
                    double speed=edge-previous[eye][side][row];
                    if (frame>=4) {
                        acceleration+=std::abs(speed-velocity[eye][side][row]);
                        ++observations;
                    }
                    previous[eye][side][row]=edge;
                    velocity[eye][side][row]=speed;
                }
            }
        }
        if (!moving && (frame==0 || flat)) {
            if (frame==0) flatReference.resize(w*h*4);
            for (unsigned y=0;y<h;++y) {
                auto* expected=flatReference.data()+y*w*4;
                auto* row=pixels+y*footprint.Footprint.RowPitch;
                if (flat) check(std::memcmp(expected,row,w*4)==0,"flat pair differs from unshifted source");
                else std::memcpy(expected,row,w*4);
            }
        }
        if (planes && strength && !flat) {
            // The fixture has three known Z planes. Measure signed separation
            // on the packed output, whose eye images each have half-width.
            const unsigned rows[]={150,210,290};
            const double meters[]={1,3,12};
            for (unsigned band=0;band<3;++band) {
                int edge[2]{};
                for (int eye=0;eye<2;++eye) {
                    auto* row=pixels+rows[band]*footprint.Footprint.RowPitch+eye*w*2;
                    int x=75;
                    while (x<145 && row[x*4]<150) ++x;
                    check(x<145,"metric test edge missing");
                    edge[eye]=x;
                }
                const double z=singlePlane ? 1.0 : meters[band];
                const double expected=w*0.25*0.128*(1/z-1./3.)/std::tan(expectedFov*std::numbers::pi/360.);
                std::cout<<"FOV="<<expectedFov<<" Z="<<z<<" separation="<<edge[0]-edge[1]<<" expected="<<expected<<"\n";
                check(std::abs(edge[0]-edge[1]-expected)<1.1,"incorrect signed metric disparity");
            }
        }
        read->Unmap(0,nullptr);
        std::cout<<"model="<<settings.model<<" strength="<<strength<<" flat="<<flat<<" different="<<differences<<" lit="<<lit<<" elapsedMs="<<ms<<"\n";
        check(lit>w*h/4 && (strength && !flat ? differences>100 : differences==0),"stereo pixel comparison");
    }
    if (moving) {
        double mean=acceleration/observations;
        std::cout<<"meanAbsoluteEdgeAcceleration="<<mean<<" SBS pixels/frame^2 observations="<<observations<<" sceneCut=matched\n";
        check(mean<0.24,"moving silhouette jitter regression");
    }
    return 0;
} catch (const std::exception& e) { std::cerr<<e.what()<<"\n"; return 1; }
  catch (const winrt::hresult_error& e) { std::wcerr<<e.message().c_str()<<"\n"; return 1; }
