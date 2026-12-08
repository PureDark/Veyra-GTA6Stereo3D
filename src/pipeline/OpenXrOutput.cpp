#include "veyra/pipeline/OpenXrOutput.h"
#include "veyra/pipeline/FrameBatch.h"
#include "veyra/pipeline/OpenXrUiFollow.h"
#include "veyra/Log.h"
#include "veyra/RuntimePaths.h"
#include <thread>
#include <chrono>
#include <mutex>
#include <deque>
#include <format>
#include <atomic>
#include <stdexcept>
#include <string_view>
#include <dxgi1_4.h>
#ifdef VEYRA_OPENXR
#define XR_USE_PLATFORM_WIN32
#define XR_USE_GRAPHICS_API_D3D12
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#endif
namespace veyra::pipeline {
using namespace std::chrono_literals;
struct OpenXrOutput::Impl {
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    unsigned width,height;
    DXGI_FORMAT format;
    mutable std::mutex mutex;
    std::wstring message=L"正在连接 OpenXR";
    std::optional<XrCameraPair> sample;
    std::chrono::steady_clock::time_point sampleAt{};
    std::deque<std::shared_ptr<XrVideoImage>> pending;
    std::vector<std::shared_ptr<XrVideoImage>> pool;
    std::vector<std::shared_ptr<XrUiImage>> uiPool;
    ComputePass uiCopy;
    std::atomic<unsigned> center{};
    uint64_t spaceEpoch=0,serial=0,lastBatch=0,lastEpoch=0;
    bool accepting=false;
    std::jthread worker;
    Impl(ID3D12Device* d,ID3D12CommandQueue* q,unsigned w,unsigned h,DXGI_FORMAT f):
        device(d),queue(q),width(w),height(h),format(f){}
    void status(std::wstring value){std::lock_guard lock(mutex);message=std::move(value);}
#ifdef VEYRA_OPENXR
    static void check(XrResult result,const char* name){
        if(XR_FAILED(result))throw std::runtime_error(std::format("{} ({})",name,int(result)));
    }
    struct Session {
        XrInstance instance{};XrSession session{};XrSpace local{},head{},space{};XrSwapchain chain{};
        XrActionSet actions{};XrAction grip{},stick{},stickClick{},trigger{},squeeze{},primary{},secondary{};
        XrPath hands[2]{};XrSpace grips[2]{};bool modifier[2]{};
        unsigned handMask=~0u;bool pico=false;
        ComPtr<ID3D12Fence> fence;
        struct CopySlot {ComPtr<ID3D12CommandAllocator> alloc;ComPtr<ID3D12GraphicsCommandList> list;
            std::shared_ptr<XrVideoImage> source;uint64_t value=0;};
        std::vector<XrSwapchainImageD3D12KHR> images;
        std::vector<CopySlot> copies;
        XrSwapchain uiChain{};unsigned uiWidth=0,uiHeight=0;int64_t swapFormat=0;
        std::vector<XrSwapchainImageD3D12KHR> uiImages;
        std::vector<CopySlot> uiCopies;
        XrUiFollow uiFollow;
        uint64_t sent=0;
        ~Session(){
            if(fence&&sent&&fence->GetCompletedValue()<sent)fence->SetEventOnCompletion(sent,nullptr);
            if(uiChain)xrDestroySwapchain(uiChain);
            if(chain)xrDestroySwapchain(chain);
            for(auto hand:grips)if(hand)xrDestroySpace(hand);
            if(space)xrDestroySpace(space);
            if(head)xrDestroySpace(head);
            if(local)xrDestroySpace(local);
            if(session)xrDestroySession(session);
            if(actions)xrDestroyActionSet(actions);
            if(instance)xrDestroyInstance(instance);
        }
    };
    static XrSpace newSpace(XrSession s,XrReferenceSpaceType type,XrPosef pose){
        XrReferenceSpaceCreateInfo info{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};info.referenceSpaceType=type;
        info.poseInReferenceSpace=pose;XrSpace result{};check(xrCreateReferenceSpace(s,&info,&result),"xrCreateReferenceSpace");return result;
    }
    void setup(Session& s){
        XrInstanceCreateInfo ci{XR_TYPE_INSTANCE_CREATE_INFO};strcpy_s(ci.applicationInfo.applicationName,"Veyra PureDark");
        ci.applicationInfo.apiVersion=XR_MAKE_VERSION(1,0,0);
        uint32_t extCount=0;check(xrEnumerateInstanceExtensionProperties(nullptr,0,&extCount,nullptr),"OpenXR extensions");
        std::vector<XrExtensionProperties> supported(extCount,{XR_TYPE_EXTENSION_PROPERTIES});
        check(xrEnumerateInstanceExtensionProperties(nullptr,extCount,&extCount,supported.data()),"OpenXR extensions");
        for(const auto& ext:supported)if(!strcmp(ext.extensionName,"XR_BD_controller_interaction"))s.pico=true;
        const char* extensions[]={XR_KHR_D3D12_ENABLE_EXTENSION_NAME,"XR_BD_controller_interaction"};
        ci.enabledExtensionCount=s.pico?2u:1u;ci.enabledExtensionNames=extensions;
        check(xrCreateInstance(&ci,&s.instance),"xrCreateInstance");
        XrSystemGetInfo gi{XR_TYPE_SYSTEM_GET_INFO};gi.formFactor=XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;XrSystemId id{};
        check(xrGetSystem(s.instance,&gi,&id),"xrGetSystem");
        PFN_xrGetD3D12GraphicsRequirementsKHR requirements{};
        check(xrGetInstanceProcAddr(s.instance,"xrGetD3D12GraphicsRequirementsKHR",reinterpret_cast<PFN_xrVoidFunction*>(&requirements)),"D3D12 requirements");
        XrGraphicsRequirementsD3D12KHR req{XR_TYPE_GRAPHICS_REQUIREMENTS_D3D12_KHR};check(requirements(s.instance,id,&req),"D3D12 adapter");
        const auto luid=device->GetAdapterLuid();if(memcmp(&req.adapterLuid,&luid,sizeof(luid)))throw std::runtime_error("HMD and player need the same GPU");
        uint32_t viewCount=0;check(xrEnumerateViewConfigurationViews(s.instance,id,XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,0,&viewCount,nullptr),"stereo configuration");
        if(viewCount!=2)throw std::runtime_error("PRIMARY_STEREO needs two views");
        XrViewConfigurationView views[2]={{XR_TYPE_VIEW_CONFIGURATION_VIEW},{XR_TYPE_VIEW_CONFIGURATION_VIEW}};
        check(xrEnumerateViewConfigurationViews(s.instance,id,XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO,2,&viewCount,views),"stereo extents");
        for(const auto& view:views)if(width>view.maxImageRectWidth||height>view.maxImageRectHeight)
            throw std::runtime_error("VR output exceeds the runtime swapchain limits");
        const D3D_FEATURE_LEVEL requested[]={req.minFeatureLevel};
        D3D12_FEATURE_DATA_FEATURE_LEVELS levels{1,requested,{}};
        if(FAILED(device->CheckFeatureSupport(D3D12_FEATURE_FEATURE_LEVELS,&levels,sizeof(levels)))||levels.MaxSupportedFeatureLevel<req.minFeatureLevel)
            throw std::runtime_error("GPU does not meet the runtime D3D12 feature level");
        XrGraphicsBindingD3D12KHR binding{XR_TYPE_GRAPHICS_BINDING_D3D12_KHR};binding.device=device.Get();binding.queue=queue.Get();
        XrSessionCreateInfo si{XR_TYPE_SESSION_CREATE_INFO};si.next=&binding;si.systemId=id;check(xrCreateSession(s.instance,&si,&s.session),"xrCreateSession");
        setupHands(s);
        const XrPosef identity{{0,0,0,1},{0,0,0}};
        s.local=newSpace(s.session,XR_REFERENCE_SPACE_TYPE_LOCAL,identity);s.head=newSpace(s.session,XR_REFERENCE_SPACE_TYPE_VIEW,identity);
        uint32_t count=0;check(xrEnumerateSwapchainFormats(s.session,0,&count,nullptr),"swapchain formats");std::vector<int64_t> formats(count);
        check(xrEnumerateSwapchainFormats(s.session,count,&count,formats.data()),"swapchain formats");
        const DXGI_FORMAT target=format==DXGI_FORMAT_R8G8B8A8_UNORM?DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:format;
        if((target!=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB&&target!=DXGI_FORMAT_R16G16B16A16_FLOAT)||
           std::find(formats.begin(),formats.end(),target)==formats.end())throw std::runtime_error("OpenXR needs SDR sRGB or linear FP16");
        XrSwapchainCreateInfo sw{XR_TYPE_SWAPCHAIN_CREATE_INFO};sw.usageFlags=XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT|XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT;
        s.swapFormat=target;sw.format=target;sw.sampleCount=sw.faceCount=sw.mipCount=1;sw.arraySize=2;sw.width=width;sw.height=height;
        check(xrCreateSwapchain(s.session,&sw,&s.chain),"xrCreateSwapchain");
        check(xrEnumerateSwapchainImages(s.chain,0,&count,nullptr),"swapchain images");
        s.images.resize(count,{XR_TYPE_SWAPCHAIN_IMAGE_D3D12_KHR});
        check(xrEnumerateSwapchainImages(s.chain,count,&count,reinterpret_cast<XrSwapchainImageBaseHeader*>(s.images.data())),"swapchain textures");
        s.copies.resize(count);
        if(FAILED(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&s.fence))))throw std::runtime_error("VR copy fence");
        for(auto& copy:s.copies){
            if(FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&copy.alloc)))||
               FAILED(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,copy.alloc.Get(),nullptr,IID_PPV_ARGS(&copy.list)))||
               FAILED(copy.list->Close()))throw std::runtime_error("VR copy allocator");
        }
    }
    static XrPath path(Session& s,const char* value){
        XrPath result{};check(xrStringToPath(s.instance,value,&result),"xrStringToPath");return result;
    }
    void setupHands(Session& s){
        s.hands[0]=path(s,"/user/hand/left");s.hands[1]=path(s,"/user/hand/right");
        XrActionSetCreateInfo set{XR_TYPE_ACTION_SET_CREATE_INFO};
        strcpy_s(set.actionSetName,"vrik");strcpy_s(set.localizedActionSetName,"Upper body VRIK");
        check(xrCreateActionSet(s.instance,&set,&s.actions),"VRIK action set");
        XrActionCreateInfo action{XR_TYPE_ACTION_CREATE_INFO};action.actionType=XR_ACTION_TYPE_POSE_INPUT;
        strcpy_s(action.actionName,"hand_grip");strcpy_s(action.localizedActionName,"Hand grip pose");
        action.countSubactionPaths=2;action.subactionPaths=s.hands;
        check(xrCreateAction(s.actions,&action,&s.grip),"VRIK grip action");
        auto create=[&](const char* name,const char* label,XrActionType type,XrAction& out){
            action.actionType=type;strcpy_s(action.actionName,name);strcpy_s(action.localizedActionName,label);
            check(xrCreateAction(s.actions,&action,&out),label);
        };
        create("stick","Thumbstick",XR_ACTION_TYPE_VECTOR2F_INPUT,s.stick);
        create("stick_click","Thumbstick click",XR_ACTION_TYPE_BOOLEAN_INPUT,s.stickClick);
        create("trigger","Trigger",XR_ACTION_TYPE_FLOAT_INPUT,s.trigger);
        create("squeeze","Side modifier",XR_ACTION_TYPE_FLOAT_INPUT,s.squeeze);
        create("primary","A or X",XR_ACTION_TYPE_BOOLEAN_INPUT,s.primary);
        create("secondary","B or Y",XR_ACTION_TYPE_BOOLEAN_INPUT,s.secondary);
        const XrActionSuggestedBinding bindings[]={{s.grip,path(s,"/user/hand/left/input/grip/pose")},
                                                   {s.grip,path(s,"/user/hand/right/input/grip/pose")}};
        auto suggest=[&](const char* profile){
            XrInteractionProfileSuggestedBinding info{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
            std::vector<XrActionSuggestedBinding> suggested(std::begin(bindings),std::end(bindings));
            const std::string_view profileName(profile);
            const bool simple=profileName.find("simple_controller")!=std::string_view::npos;
            const bool vive=profileName.find("vive_controller")!=std::string_view::npos;
            const bool index=profileName.find("index_controller")!=std::string_view::npos;
            const bool touch=profileName.find("touch_controller")!=std::string_view::npos||profileName.find("bytedance")!=std::string_view::npos;
            for(unsigned e=0;e<2&&!simple;++e){
                const std::string hand=e?"/user/hand/right/input/":"/user/hand/left/input/";
                auto bind=[&](XrAction a,const char* suffix){suggested.push_back({a,path(s,(hand+suffix).c_str())});};
                bind(s.stick,vive?"trackpad":"thumbstick");bind(s.stickClick,vive?"trackpad/click":"thumbstick/click");
                bind(s.trigger,"trigger/value");bind(s.squeeze,(vive||profileName.find("microsoft")!=std::string_view::npos)?"squeeze/click":"squeeze/value");
                if(touch||index){bind(s.primary,e||index?"a/click":"x/click");bind(s.secondary,e||index?"b/click":"y/click");}
            }
            info.interactionProfile=path(s,profile);info.countSuggestedBindings=unsigned(suggested.size());info.suggestedBindings=suggested.data();
            const auto result=xrSuggestInteractionProfileBindings(s.instance,&info);
            if(result==XR_ERROR_PATH_UNSUPPORTED)return;
            check(result,"VRIK suggested bindings");
        };
        for(auto profile:{"/interaction_profiles/khr/simple_controller","/interaction_profiles/oculus/touch_controller",
            "/interaction_profiles/valve/index_controller","/interaction_profiles/htc/vive_controller",
            "/interaction_profiles/microsoft/motion_controller"})suggest(profile);
        if(s.pico){suggest("/interaction_profiles/bytedance/pico_neo3_controller");suggest("/interaction_profiles/bytedance/pico4_controller");}
        XrSessionActionSetsAttachInfo attach{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};attach.countActionSets=1;attach.actionSets=&s.actions;
        check(xrAttachSessionActionSets(s.session,&attach),"VRIK attach actions");
        for(unsigned e=0;e<2;++e){
            XrActionSpaceCreateInfo info{XR_TYPE_ACTION_SPACE_CREATE_INFO};info.action=s.grip;info.subactionPath=s.hands[e];info.poseInActionSpace.orientation.w=1;
            check(xrCreateActionSpace(s.session,&info,&s.grips[e]),"VRIK grip space");
        }
    }
    void locateHands(Session& s,XrTime time,XrCameraPair& pair){
        XrActiveActionSet active{s.actions,XR_NULL_PATH};XrActionsSyncInfo sync{XR_TYPE_ACTIONS_SYNC_INFO};
        sync.countActiveActionSets=1;sync.activeActionSets=&active;const auto result=xrSyncActions(s.session,&sync);
        check(result,"VRIK sync actions");
        if(result==XR_SUCCESS){
            std::array<XrControllerInput,2> controls{};
            for(unsigned e=0;e<2;++e){
                XrActionStateGetInfo get{XR_TYPE_ACTION_STATE_GET_INFO};get.subactionPath=s.hands[e];
                auto scalar=[&](XrAction a){get.action=a;XrActionStateFloat state{XR_TYPE_ACTION_STATE_FLOAT};check(xrGetActionStateFloat(s.session,&get,&state),"VR analog input");return state.isActive?state.currentState:0.f;};
                auto button=[&](XrAction a){get.action=a;XrActionStateBoolean state{XR_TYPE_ACTION_STATE_BOOLEAN};check(xrGetActionStateBoolean(s.session,&get,&state),"VR button input");return state.isActive&&state.currentState;};
                get.action=s.stick;XrActionStateVector2f axis{XR_TYPE_ACTION_STATE_VECTOR2F};check(xrGetActionStateVector2f(s.session,&get,&axis),"VR stick input");
                if(axis.isActive){controls[e].x=axis.currentState.x;controls[e].y=axis.currentState.y;}
                controls[e].trigger=scalar(s.trigger);const float side=scalar(s.squeeze);
                s.modifier[e]=side>(s.modifier[e]?.45f:.55f);controls[e].modifier=s.modifier[e];
                controls[e].click=button(s.stickClick);controls[e].primary=button(s.primary);controls[e].secondary=button(s.secondary);
            }
            pair.controls=controls;
        }else s.modifier[0]=s.modifier[1]=false;
        unsigned mask=0;std::array<g6v_tracking_pose,2> poses{};
        if(result==XR_SUCCESS)for(unsigned e=0;e<2;++e){
            XrActionStateGetInfo info{XR_TYPE_ACTION_STATE_GET_INFO};info.action=s.grip;info.subactionPath=s.hands[e];
            XrActionStatePose state{XR_TYPE_ACTION_STATE_POSE};check(xrGetActionStatePose(s.session,&info,&state),"VRIK grip active");
            if(!state.isActive)continue;
            XrSpaceLocation location{XR_TYPE_SPACE_LOCATION};check(xrLocateSpace(s.grips[e],s.space,time,&location),"VRIK locate grip");
            constexpr auto valid=XR_SPACE_LOCATION_ORIENTATION_VALID_BIT|XR_SPACE_LOCATION_POSITION_VALID_BIT;
            if((location.locationFlags&valid)!=valid)continue;
            memcpy(poses[e].position,&location.pose.position,12);memcpy(poses[e].rotation,&location.pose.orientation,16);mask|=1u<<e;
        }
        if(mask!=s.handMask){s.handMask=mask;log::info("openxr-hands",std::format("left={} right={} space={} sample={}",bool(mask&1),bool(mask&2),pair.space,pair.sample));}
        if(mask==3)pair.grips=poses;
    }
    void resetSpace(Session& s,XrTime at){
        XrSpaceLocation head{XR_TYPE_SPACE_LOCATION};check(xrLocateSpace(s.head,s.local,at,&head),"xrLocateSpace");
        constexpr auto valid=XR_SPACE_LOCATION_ORIENTATION_VALID_BIT|XR_SPACE_LOCATION_POSITION_VALID_BIT;
        if((head.locationFlags&valid)!=valid)return;
        // Recenter the head position and yaw, retaining the runtime's gravity axis.
        const auto& q=head.pose.orientation;const float yaw=std::atan2(2*(q.x*q.z+q.w*q.y),1-2*(q.x*q.x+q.y*q.y));
        XrPosef origin{{0,std::sin(.5f*yaw),0,std::cos(.5f*yaw)},head.pose.position};
        auto space=newSpace(s.session,XR_REFERENCE_SPACE_TYPE_LOCAL,origin);if(s.space)xrDestroySpace(s.space);s.space=space;
        std::lock_guard lock(mutex);++spaceEpoch;pending.clear();sample.reset();
    }
    bool locate(Session& s,XrTime time){
        XrViewLocateInfo info{XR_TYPE_VIEW_LOCATE_INFO};info.viewConfigurationType=XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
        info.space=s.space;info.displayTime=time;XrViewState state{XR_TYPE_VIEW_STATE};uint32_t count=0;
        XrView views[2]={{XR_TYPE_VIEW},{XR_TYPE_VIEW}};
        check(xrLocateViews(s.session,&info,&state,2,&count,views),"xrLocateViews");
        constexpr auto valid=XR_VIEW_STATE_ORIENTATION_VALID_BIT|XR_VIEW_STATE_POSITION_VALID_BIT;
        std::lock_guard lock(mutex);
        if(count!=2||(state.viewStateFlags&valid)!=valid){sample.reset();pending.clear();message=L"等待头显位置与方向";return false;}
        XrCameraPair pair{};pair.sample=++serial;pair.space=spaceEpoch;pair.time=time;
        for(unsigned e=0;e<2;++e){auto& dst=pair.eye[e];const auto& src=views[e];
            memcpy(dst.orientation.data(),&src.pose.orientation,16);memcpy(dst.position.data(),&src.pose.position,12);
            dst.tangent={std::tan(src.fov.angleLeft),std::tan(src.fov.angleRight),std::tan(src.fov.angleDown),std::tan(src.fov.angleUp)};
        }
        g6a_vr_pose wire{};
        if(!xrWireCamera(pair,wire)){sample.reset();pending.clear();message=L"头显姿态或视野无效";return false;}
        locateHands(s,time,pair);
        sample=pair;sampleAt=std::chrono::steady_clock::now();return true;
    }
    void copyImage(Session& s,const std::shared_ptr<XrVideoImage>& image,bool ui=false){
        if(ui&&!s.uiChain){
            const auto d=image->ui->texture->GetDesc();s.uiWidth=unsigned(d.Width);s.uiHeight=d.Height;
            XrSwapchainCreateInfo sw{XR_TYPE_SWAPCHAIN_CREATE_INFO};
            sw.usageFlags=XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT|XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT;
            sw.format=s.swapFormat;sw.sampleCount=sw.faceCount=sw.mipCount=sw.arraySize=1;sw.width=s.uiWidth;sw.height=s.uiHeight;
            check(xrCreateSwapchain(s.session,&sw,&s.uiChain),"UI swapchain");uint32_t count=0;
            check(xrEnumerateSwapchainImages(s.uiChain,0,&count,nullptr),"UI images");
            s.uiImages.resize(count,{XR_TYPE_SWAPCHAIN_IMAGE_D3D12_KHR});
            check(xrEnumerateSwapchainImages(s.uiChain,count,&count,reinterpret_cast<XrSwapchainImageBaseHeader*>(s.uiImages.data())),"UI textures");
            s.uiCopies.resize(count);
            for(auto& c:s.uiCopies)if(FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&c.alloc)))||
                FAILED(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,c.alloc.Get(),nullptr,IID_PPV_ARGS(&c.list)))||FAILED(c.list->Close()))throw std::runtime_error("UI copy allocator");
        }
        const auto chain=ui?s.uiChain:s.chain;
        auto& copies=ui?s.uiCopies:s.copies;auto& images=ui?s.uiImages:s.images;
        const unsigned w=ui?s.uiWidth:width,h=ui?s.uiHeight:height;
        auto* source=ui?image->ui->texture.Get():image->texture.Get();
        uint32_t index=0;XrSwapchainImageAcquireInfo acquire{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
        check(xrAcquireSwapchainImage(chain,&acquire,&index),"xrAcquireSwapchainImage");
        XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};wait.timeout=XR_INFINITE_DURATION;
        check(xrWaitSwapchainImage(chain,&wait),"xrWaitSwapchainImage");
        auto& copy=copies.at(index);
        if(copy.value&&s.fence->GetCompletedValue()<copy.value)s.fence->SetEventOnCompletion(copy.value,nullptr);
        if(FAILED(copy.alloc->Reset())||FAILED(copy.list->Reset(copy.alloc.Get(),nullptr)))throw std::runtime_error("VR copy reset");
        auto* dst=images[index].texture;
        D3D12_RESOURCE_BARRIER b{};b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition={dst,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_DEST};
        copy.list->ResourceBarrier(1,&b);
        D3D12_TEXTURE_COPY_LOCATION src{source,D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        for(unsigned eye=0;eye<(ui?1u:2u);++eye){
            D3D12_TEXTURE_COPY_LOCATION dest{dst,D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};dest.SubresourceIndex=eye;
            D3D12_BOX box{eye*w,0,0,(eye+1)*w,h,1};copy.list->CopyTextureRegion(&dest,0,0,0,&src,&box);
        }
        std::swap(b.Transition.StateBefore,b.Transition.StateAfter);copy.list->ResourceBarrier(1,&b);
        if(FAILED(copy.list->Close()))throw std::runtime_error("VR copy close");
        ID3D12CommandList* lists[]={copy.list.Get()};queue->ExecuteCommandLists(1,lists);copy.source=image;
        if(FAILED(queue->Signal(s.fence.Get(),s.sent+1)))throw std::runtime_error("VR copy signal");
        copy.value=++s.sent;
        XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};check(xrReleaseSwapchainImage(chain,&release),"xrReleaseSwapchainImage");
        for(auto& completed:copies)if(completed.value<=s.fence->GetCompletedValue())completed.source.reset();
    }
    void run(std::stop_token stop){
        Session s;setup(s);bool running=false,reset=true;unsigned centered=center.load();XrTime changeTime=0;
        std::shared_ptr<XrVideoImage> displayed;
        XrTime anchorTime=0,displayedAt=0;int64_t anchorPts=0;
        auto invalidate=[&]{
            s.uiFollow.reset();displayed.reset();anchorTime=0;std::lock_guard lock(mutex);sample.reset();pending.clear();accepting=false;
        };
        status(L"等待 OpenXR 会话");
        bool exitRequested=false;
        auto exitDeadline=std::chrono::steady_clock::time_point::max();
        while(true){
            if(stop.stop_requested()){
                if(!running)return;
                if(!exitRequested){
                    check(xrRequestExitSession(s.session),"xrRequestExitSession");
                    exitRequested=true;exitDeadline=std::chrono::steady_clock::now()+3s;
                    invalidate();
                }
                if(std::chrono::steady_clock::now()>=exitDeadline){
                    log::warn("openxr","Session exit timed out before STOPPING");return;
                }
            }
            XrEventDataBuffer event{XR_TYPE_EVENT_DATA_BUFFER};XrResult poll;
            while((poll=xrPollEvent(s.instance,&event))==XR_SUCCESS){
                if(event.type==XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING)return;
                if(event.type==XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING){
                    auto& change=reinterpret_cast<XrEventDataReferenceSpaceChangePending&>(event);
                    if(change.referenceSpaceType==XR_REFERENCE_SPACE_TYPE_LOCAL)changeTime=change.changeTime;
                }
                if(event.type==XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED){
                    const auto state=reinterpret_cast<XrEventDataSessionStateChanged&>(event).state;
                    if(state==XR_SESSION_STATE_READY){XrSessionBeginInfo begin{XR_TYPE_SESSION_BEGIN_INFO};begin.primaryViewConfigurationType=XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
                        check(xrBeginSession(s.session,&begin),"xrBeginSession");running=true;reset=true;}
                    if(state==XR_SESSION_STATE_STOPPING){invalidate();check(xrEndSession(s.session),"xrEndSession");running=false;if(exitRequested)return;}
                    if(state==XR_SESSION_STATE_EXITING||state==XR_SESSION_STATE_LOSS_PENDING)return;
                }
                event={XR_TYPE_EVENT_DATA_BUFFER};
            }
            check(poll,"xrPollEvent");if(!running){std::this_thread::sleep_for(10ms);continue;}
            XrFrameState frame{XR_TYPE_FRAME_STATE};XrFrameWaitInfo wait{XR_TYPE_FRAME_WAIT_INFO};check(xrWaitFrame(s.session,&wait,&frame),"xrWaitFrame");
            XrFrameBeginInfo begin{XR_TYPE_FRAME_BEGIN_INFO};check(xrBeginFrame(s.session,&begin),"xrBeginFrame");
            const auto time=frame.predictedDisplayTime;
            if(reset||centered!=center.load()||(changeTime&&time>=changeTime)){
                invalidate();auto old=spaceEpoch;resetSpace(s,time);reset=spaceEpoch==old;centered=center.load();changeTime=0;
            }
            bool tracked=!reset&&s.space&&locate(s,time);
            if(!tracked){s.uiFollow.reset();displayed.reset();anchorTime=0;}
            std::shared_ptr<XrVideoImage> next;
            {
                std::lock_guard lock(mutex);accepting=tracked&&frame.shouldRender;
                if(!accepting){pending.clear();displayed.reset();anchorTime=0;}
                while(!pending.empty()&&pending.front()->views.space!=spaceEpoch)pending.pop_front();
                if(accepting&&!pending.empty()){
                    const auto& first=pending.front();
                    if(!anchorTime||!displayed||first->epoch!=displayed->epoch||first->revision!=displayed->revision||
                       first->history!=displayed->history||first->session!=displayed->session||first->pts<=displayed->pts||
                       std::abs((first->pts-anchorPts)*100-(time-anchorTime))>150000000){
                        anchorTime=time;anchorPts=first->pts;
                    }
                    const auto due=anchorPts+(time-anchorTime+frame.predictedDisplayPeriod/2)/100;
                    while(!pending.empty()&&pending.front()->pts<=due){next=pending.front();pending.pop_front();}
                }
            }
            if(next){copyImage(s,next);if(next->ui&&(!displayed||next->ui!=displayed->ui))copyImage(s,next,true);displayed=next;displayedAt=time;status(s.handMask==3?L"正在显示 VR 双眼画面 · 双手柄已追踪":L"正在显示 VR 双眼画面 · 等待双手柄追踪");}
            if(displayed&&time-displayedAt>250000000){displayed.reset();anchorTime=0;}
            XrCompositionLayerProjectionView eyes[2]={{XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW},{XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW}};
            XrCompositionLayerProjection layer{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
            layer.space=s.space;layer.viewCount=2;layer.views=eyes;
            if(displayed)for(unsigned e=0;e<2;++e){
                const auto& camera=displayed->views.eye[e];const auto& t=camera.tangent;
                memcpy(&eyes[e].pose.orientation,camera.orientation.data(),16);memcpy(&eyes[e].pose.position,camera.position.data(),12);
                eyes[e].fov={std::atan(t[0]),std::atan(t[1]),std::atan(t[3]),std::atan(t[2])};
                eyes[e].subImage={s.chain,{{0,0},{int(width),int(height)}},e};
            }
            if(tracked&&!displayed)status(L"头显已定位，等待 PS5 数据模式及相机回执");
            XrCompositionLayerQuad panel{XR_TYPE_COMPOSITION_LAYER_QUAD};
            bool haveUi=displayed&&displayed->ui&&s.uiChain;
            if(haveUi){
                XrCameraPair current;{std::lock_guard lock(mutex);current=*sample;}
                const auto pose=s.uiFollow.update(current);
                panel.space=s.space;panel.eyeVisibility=XR_EYE_VISIBILITY_BOTH;
                panel.layerFlags=XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
                memcpy(&panel.pose.position,pose.position.data(),12);memcpy(&panel.pose.orientation,pose.orientation.data(),16);
                panel.size={1.2f,1.2f*float(s.uiHeight)/s.uiWidth};
                panel.subImage={s.uiChain,{{0,0},{int(s.uiWidth),int(s.uiHeight)}},0};
            }else s.uiFollow.reset();
            const XrCompositionLayerBaseHeader* layers[]={reinterpret_cast<const XrCompositionLayerBaseHeader*>(&layer),
                reinterpret_cast<const XrCompositionLayerBaseHeader*>(&panel)};
            XrFrameEndInfo end{XR_TYPE_FRAME_END_INFO};end.displayTime=time;end.environmentBlendMode=XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
            if(!exitRequested&&frame.shouldRender&&displayed){end.layerCount=haveUi?2:1;end.layers=layers;}
            check(xrEndFrame(s.session,&end),"xrEndFrame");
        }
    }
#endif
    void main(std::stop_token stop){
#ifdef VEYRA_OPENXR
        auto path=runtime::applicationRoot()/L"openxr_loader.dll";
        HMODULE loader=LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
        if(!loader){status(L"缺少 openxr_loader.dll");return;}
        while(!stop.stop_requested()){
            try{run(stop);}catch(const std::exception& e){
                auto error=std::string(e.what());log::warn("openxr",error);status(L"OpenXR · "+std::wstring(error.begin(),error.end()));
            }
            {std::lock_guard lock(mutex);accepting=false;pending.clear();sample.reset();}
            for(unsigned i=0;i<30&&!stop.stop_requested();++i)std::this_thread::sleep_for(100ms);
        }
        FreeLibrary(loader);
#else
        status(L"此构建未包含 OpenXR SDK");
#endif
    }
};
OpenXrOutput::OpenXrOutput(ID3D12Device* d,ID3D12CommandQueue* q,unsigned width,unsigned height,DXGI_FORMAT format)
    :p_(std::make_unique<Impl>(d,q,width,height,format)){
    p_->worker=std::jthread([p=p_.get()](std::stop_token stop){p->main(stop);});
}
OpenXrOutput::~OpenXrOutput()=default;
std::wstring OpenXrOutput::status()const{std::lock_guard lock(p_->mutex);return p_->message;}
void OpenXrOutput::recenter(unsigned serial){p_->center=serial;}
std::optional<XrCameraPair> OpenXrOutput::tracking()const{
    std::lock_guard lock(p_->mutex);if(std::chrono::steady_clock::now()-p_->sampleAt>150ms)return {};return p_->sample;
}
std::shared_ptr<XrUiImage> OpenXrOutput::captureUi(ID3D12GraphicsCommandList* list,StateTracker& tracker,ID3D12Resource* source){
    auto& p=*p_;if(!source)return {};
    const auto desc=source->GetDesc();
    if(!p.uiCopy.pso){std::vector<uint8_t> cs;if(!p.uiCopy.loadShader("G6XrUiCopy.dxil",cs)||!p.uiCopy.create(p.device.Get(),cs,28,1,1,4))return {};}
    for(auto& video:p.pool)if(video.use_count()==1)video->ui.reset();
    auto it=std::find_if(p.uiPool.begin(),p.uiPool.end(),[](const auto& x){return x.use_count()==1;});
    if(it==p.uiPool.end()){
        if(p.uiPool.size()>=14)return {};
        auto image=std::make_shared<XrUiImage>();image->texture=makeTexture(p.device.Get(),unsigned(desc.Width),desc.Height,p.format,true);
        if(!image->texture)return {};p.uiPool.push_back(image);it=std::prev(p.uiPool.end());
    }
    const auto image=*it;const unsigned base=2*unsigned(it-p.uiPool.begin());auto& pass=p.uiCopy;
    if(image->texture->GetDesc().Width!=desc.Width||image->texture->GetDesc().Height!=desc.Height)return {};
    if(image->source&&image->source!=source)return {};
    if(!image->source){makeSrv(p.device.Get(),source,desc.Format,cpuHandleOf(pass,base));makeUav(p.device.Get(),image->texture.Get(),p.format,cpuHandleOf(pass,base+1));image->source=source;}
    tracker.transition(list,source,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);tracker.transition(list,image->texture.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    const uint32_t args[]={unsigned(desc.Width),desc.Height,p.format==DXGI_FORMAT_R8G8B8A8_UNORM?1u:0u,0};
    pass.bind(list,reinterpret_cast<const float*>(args),gpuHandleOf(pass,base).ptr,gpuHandleOf(pass,base+1).ptr);list->Dispatch((args[0]+7)/8,(args[1]+7)/8,1);
    tracker.uavBarrier(list,image->texture.Get());tracker.transition(list,image->texture.Get(),D3D12_RESOURCE_STATE_COMMON);
    tracker.transition(list,source,D3D12_RESOURCE_STATE_COMMON);return image;
}
std::shared_ptr<XrVideoImage> OpenXrOutput::capture(ID3D12GraphicsCommandList* list,StateTracker& tracker,ID3D12Resource* src,
    const XrCameraPair& views,uint64_t session,uint64_t render,uint64_t history,uint64_t epoch,uint64_t revision,int64_t pts,std::shared_ptr<XrUiImage> ui){
    auto& p=*p_;{std::lock_guard lock(p.mutex);if(!p.accepting||views.space!=p.spaceEpoch)return {};}
    if(!src||src->GetDesc().Width!=2ull*p.width||src->GetDesc().Height!=p.height)return {};
    auto it=std::find_if(p.pool.begin(),p.pool.end(),[](const auto& x){return x.use_count()==1;});
    if(it==p.pool.end()){
        if(p.pool.size()>=14)return {};
        auto image=std::make_shared<XrVideoImage>();image->texture=makeTexture(p.device.Get(),2*p.width,p.height,p.format,false);
        if(!image->texture)return {};p.pool.push_back(image);it=std::prev(p.pool.end());
    }
    auto image=*it;image->ui=std::move(ui);image->views=views;image->session=session;image->render=render;image->history=history;image->epoch=epoch;image->revision=revision;image->pts=pts;
    tracker.transition(list,src,D3D12_RESOURCE_STATE_COPY_SOURCE);
    tracker.transition(list,image->texture.Get(),D3D12_RESOURCE_STATE_COPY_DEST);list->CopyResource(image->texture.Get(),src);
    tracker.transition(list,image->texture.Get(),D3D12_RESOURCE_STATE_COMMON);tracker.transition(list,src,D3D12_RESOURCE_STATE_COMMON);return image;
}
void OpenXrOutput::publish(const FrameBatch& batch){
    auto& p=*p_;std::lock_guard lock(p.mutex);if(!p.accepting||!batch.count)return;
    if(batch.identity.epoch==p.lastEpoch&&batch.batchId<=p.lastBatch)return;
    p.lastBatch=batch.batchId;p.lastEpoch=batch.identity.epoch;
    for(unsigned i=0;i<batch.count;++i){
        const auto& f=batch.frames[i];if(!f.xrImage||f.xrImage->views.space!=p.spaceEpoch||
            (f.kind==FrameKind::Generated&&f.validity!=GenerationValidity::Valid))continue;
        if(!p.pending.empty()&&(p.pending.back()->epoch!=f.xrImage->epoch||p.pending.back()->revision!=f.xrImage->revision||
            p.pending.back()->session!=f.xrImage->session||p.pending.back()->history!=f.xrImage->history||p.pending.back()->pts>=f.pts100ns))p.pending.clear();
        if(p.pending.size()>=8)p.pending.pop_front();p.pending.push_back(f.xrImage);
    }
}
}
