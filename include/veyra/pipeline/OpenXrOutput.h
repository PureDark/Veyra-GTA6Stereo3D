#pragma once
#include "GpuPassUtils.h"
#include "OpenXrViews.h"
#include <memory>
#include <optional>
namespace veyra::pipeline {
struct FrameBatch;
struct XrUiImage { ComPtr<ID3D12Resource> texture;ID3D12Resource* source=nullptr; };
struct XrVideoImage {
    std::shared_ptr<XrUiImage> ui;
    ComPtr<ID3D12Resource> texture;
    XrCameraPair views;
    uint64_t render=0,session=0,history=0,epoch=0,revision=0;
    int64_t pts=0;
};
class OpenXrOutput {
    struct Impl;
    std::unique_ptr<Impl> p_;
public:
    OpenXrOutput(ID3D12Device*,ID3D12CommandQueue*,unsigned width,unsigned height,DXGI_FORMAT);
    ~OpenXrOutput();
    std::optional<XrCameraPair> tracking()const;
    std::wstring status()const;
    void recenter(unsigned serial);
    std::shared_ptr<XrUiImage> captureUi(ID3D12GraphicsCommandList*,StateTracker&,ID3D12Resource*);
    std::shared_ptr<XrVideoImage> capture(ID3D12GraphicsCommandList*,StateTracker&,ID3D12Resource*,
        const XrCameraPair&,uint64_t session,uint64_t render,uint64_t history,uint64_t epoch,uint64_t revision,int64_t pts,std::shared_ptr<XrUiImage> ui={});
    void publish(const FrameBatch&);
};
}
