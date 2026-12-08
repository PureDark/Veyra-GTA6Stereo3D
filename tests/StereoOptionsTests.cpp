#include "../src/ui/bridge/StereoPreferences.h"
#include "veyra/pipeline/G6CameraSettings.h"
#include "../src/engine/pbzvision/stereo/NvidiaCadence.h"
#include "../src/engine/pbzvision/stereo/NvidiaExposureTiming.h"
#include <QGuiApplication>
#include <QQmlEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QJsonDocument>
#include <QJsonObject>
#include <cmath>
#include <limits>
#include "veyra/pipeline/MonoDibrHead.h"
#include "veyra/pipeline/SimulatedHmd.h"
#include <iostream>
#include <stdexcept>
using namespace veyra;
void check(bool b,const char* why){if(!b)throw std::runtime_error(why);}
void near(double a,double b){check(std::abs(a-b)<1e-5*std::max(1.0,std::abs(b)),"projection mismatch");}
int main(int argc,char** argv) try {
    qputenv("QT_QPA_PLATFORM","offscreen");QGuiApplication app(argc,argv);
    QVariantMap prefs{{"stereoOutput",4},{"stereoModel",7},{"stereoEyeSeparationMm",72},{"stereoConvergenceMm",2500},
        {"stereoVisionHz",240},{"stereoVisionOffset240",-1400},{"stereoVisionExposure240",1700},
        {"stereoVisionOffset120",4300},{"stereoVisionSwap240",false},{"stereoSwapEyes",true},{"stereoAfwMode",5},{"stereoMonoL1",false},{"stereoMonoVehicles",false},{"stereoMonoMeasure",true}};
    const auto json=QJsonDocument(QJsonObject::fromVariantMap(prefs)).toJson();
    auto s=ui::readStereoSettings(QJsonDocument::fromJson(json).object().toVariantMap());
    check(s.afwMode==5,"mono mode preference persistence");
    check(s.monoStatic&&!s.monoL1&&!s.monoVehicles&&s.monoMeasure,"mono layer preferences");
    {
        struct Sample {std::array<float,6> eyes;uint64_t frame,time;bool valid;};
        pipeline::MonoDibrHead pose;engine::StereoSettings settings;settings.headFollow=true;settings.output=2;settings.headSmoothingPercent=0;
        Sample sample{{-.032f,0,.6f,.032f,0,.6f},1,1,true};
        auto v=pose.update(settings,sample,1000000);near(v[0],-.032);near(v[5],0);
        sample.eyes={.068f,.02f,.65f,.132f,.02f,.65f};sample.frame++;
        v=pose.update(settings,sample,1010000);near(v[0],.068);near(v[1],.02);near(v[2],.05);
        auto repeat=pose.update(settings,sample,1010000);check(v==repeat,"head repeated timestamp drift");
        v=pose.update(settings,sample,1300001);near(v[0],-.032);near(v[2],0);
        sample.frame++;v=pose.update(settings,sample,1310000);near(v[0],-.032);near(v[2],0);
        sample.eyes[0]+=1;sample.eyes[3]+=1;sample.frame++;
        v=pose.update(settings,sample,1320000);near((v[0]+v[3])*.5,.15);
        settings.cameraRecenter++;v=pose.update(settings,sample,1330000);near(v[0],-.032);
        sample.eyes[1]-=.01f;sample.eyes[4]+=.01f;sample.frame++;
        v=pose.update(settings,sample,1340000);check(v[1]<0&&v[4]>0,"eye-line tilt lost");
        sample.eyes[2]=std::numeric_limits<float>::quiet_NaN();
        v=pose.update(settings,sample,1350000);near(v[0],-.032);near(v[1],0);
        settings.output=1;sample.valid=false;v=pose.update(settings,sample,1360000);near(v[3],.032);
        std::cout<<"PASS local head XYZ, eye-line tilt, recenter, repeated sample, clamping, stale/invalid fallback\n";
    }
    {
        QVariantMap p{{"stereoSimulatedHmd",true},{"stereoSimulatedHmdProfile",1},{"stereoSimulatedHmdMotion",3},
            {"stereoOpenXr",true},{"stereoAfwMode",0},{"stereoOutput",1},{"stereoModel",7},{"stereoCameraEnabled",true}};
        auto mock=ui::readStereoSettings(QJsonDocument::fromJson(QJsonDocument(QJsonObject::fromVariantMap(p)).toJson()).object().toVariantMap());
        check(mock.valid()&&mock.simulatedHmd&&!mock.openXr&&mock.afwMode==0,"mock persistence/AER/runtime separation");
        check(pipeline::g6::cameraControl(mock,1).projection==G6A_OPENXR_FOV,"independent mock FOV routing");
        mock.afwMode=5;auto mono=pipeline::g6::cameraControl(mock,2);
        check(mock.valid()&&mono.enabled&&mono.projection==G6A_OPENXR_MONO,"DIBR HMD centre control");
        mock.simulatedHmd=false;mock.openXr=true;mono=pipeline::g6::cameraControl(mock,3);
        check(mono.enabled&&mono.projection==G6A_OPENXR_MONO,"real OpenXR DIBR centre control");
        mock.afwMode=4;mono=pipeline::g6::cameraControl(mock,4);
        check(mono.enabled&&mono.projection==G6A_OPENXR_FOV,"real OpenXR AFW control");
        mock.afwMode=7;mono=pipeline::g6::cameraControl(mock,5);
        check(mock.valid()&&mono.enabled&&mono.projection==G6A_OPENXR_MONO,"flat MONO must use one tracked centre camera");
        mock.openXr=false;mock.simulatedHmd=true;mock.afwMode=5;
        mock.simulatedHmdProfile=2;check(!mock.valid(),"invalid headset");mock.simulatedHmdProfile=0;
        mock.simulatedHmdMotion=4;check(!mock.valid(),"invalid motion");
        pipeline::SimulatedHmd source;pipeline::SimulatedHmdSettings settings{true,0,3,64,0};
        auto first=source.locate(settings,1000000);check(first.has_value(),"initial pose");
        near(first->eye[0].position[0],-.032);near(first->eye[1].position[0],.032);
        auto moved=source.locate(settings,3000000);check(moved&&moved->sample>first->sample&&moved->time>first->time,"fresh samples");
        near((moved->eye[0].position[0]+moved->eye[1].position[0])*.5,.15);
        double distance=0;for(unsigned a=0;a<3;++a)distance+=std::pow(moved->eye[1].position[a]-moved->eye[0].position[a],2);
        near(std::sqrt(distance),.064);check(moved->eye[0].position[2]>moved->eye[1].position[2],"yaw rotates IPD");
        auto centre=pipeline::xrMonoSource(*moved);check(bool(centre),"mono source");
        check(centre->eye[0].position==centre->eye[1].position,"no alternating-eye source");
        near(centre->eye[0].position[0],.15);near(centre->eye[0].position[1],.06);near(centre->eye[0].position[2],-.08);
        std::array<float,6> offsets{};check(pipeline::xrMonoEyeOffsets(*moved,offsets),"mono relative eyes");
        near(offsets[0],-.032);near(offsets[3],.032);near(offsets[1],0);near(offsets[2],0);near(offsets[4],0);near(offsets[5],0);
        auto at15=pipeline::xrFlatMonoViews(*moved,1500),at3=pipeline::xrFlatMonoViews(*moved,3000),atInf=pipeline::xrFlatMonoViews(*moved,0);
        check(at15&&at3&&atInf,"flat mono views");
        for(unsigned e=0;e<2;++e){
            near(at15->eye[e].tangent[0]-centre->eye[e].tangent[0],-offsets[e*3]/1.5f);
            near(at3->eye[e].tangent[0]-centre->eye[e].tangent[0],-offsets[e*3]/3.f);
            check(atInf->eye[e].tangent==centre->eye[e].tangent,"infinite plane parallel rays");
            check(at15->eye[e].position==moved->eye[e].position,"submitted actual eye origins");
            // The same original pixel at centre tangent x intersects z=-d at
            // the same x in both eyes; no scene depth or per-object parallax.
            near(offsets[e*3]+1.5*(at15->eye[e].tangent[0]-centre->eye[e].tangent[0]),0);
        }
        check(!pipeline::xrFlatMonoViews(*moved,1),"invalid mono distance");
        auto end=*at3;end.time+=100;for(auto& eye:end.eye){eye.position[0]+=2;for(float& v:eye.orientation)v=-v;}
        auto middle=pipeline::xrInterpolateViews(*at3,end,.5f);
        near(middle.eye[0].position[0],at3->eye[0].position[0]+1);near(middle.eye[0].orientation[3],at3->eye[0].orientation[3]);
        check(middle.time==at3->time+50,"FG phase pose time");
        auto bad=*moved;bad.eye[1].orientation={0,0,0,1};check(pipeline::xrMonoSource(bad).has_value(),"canted source supported");bad.eye[1].orientation[3]=2;check(!pipeline::xrMonoSource(bad),"invalid canted orientation rejected");
        for(unsigned profile=0;profile<2;++profile){settings.profile=profile;auto pose=source.locate(settings,4000000+profile);
            g6a_vr_fov wire{};check(pose&&pipeline::xrWireCamera(*pose,wire),"mock protocol");
            near(2*std::atan(1/wire.focal_x[0])*180/3.141592653589793,profile?105:110);
            near(2*std::atan(1/wire.pose.focal_y[0])*180/3.141592653589793,profile?105:96);
        }
        settings.recenter++;auto centred=source.locate(settings,6000000);near(centred->eye[0].position[0],-.032);
        settings.enabled=false;check(!source.locate(settings,7000000),"disabled simulation");
        settings.enabled=true;auto restart=source.locate(settings,8000000);near(restart->eye[0].position[0],-.032);
        std::cout<<"PASS simulated HMD persistence, exact FOV, rotated 64mm IPD, recenter and runtime exclusion\n";
    }
    check(s.valid()&&s.output==4&&s.eyeSeparationMm==72&&s.convergenceMm==2500&&s.physicalParameters&&s.swapEyes,"preference round trip");
    check(s.visionProfile()==3&&s.visionOffsets[3]==-1400&&s.visionExposures[3]==1700&&!s.visionSwaps[3]&&s.visionOffsets[0]==4300,"independent rate profiles");
    s.cameraEnabled=true;s.afwMode=5;
    check(s.valid()&&!pipeline::g6::cameraControl(s,7).enabled,"mono DIBR must not alternate game cameras");
    check(pipeline::g6::cameraControl(s,7).warp_mode<=3,"sender control mode ABI");
    for(unsigned mode=0;mode<5;mode++){s.afwMode=mode;check(pipeline::g6::cameraControl(s,7).enabled,"legacy camera mode changed");}
    s.afwMode=7;check(s.valid(),"MONO rejected");
    s.afwMode=8;check(!s.valid(),"unknown mode accepted");
    for(bool reverse:{false,true})for(unsigned far:{0u,100000u}){
        s.nativeReversed=reverse;s.nativeFarMm=far;
        const auto [a,b]=engine::nativeDepthCoefficients(s);
        auto depth=[&](float z){return a+b/z;};
        near(depth(.1f),reverse?1:0);
        near(far?depth(100):a,reverse?0:1);
        for(float z:{.2f,1.f,2.5f,20.f})near(b/(depth(z)-a),z);
    }
    s={};s.projectionMode=5;s.referenceDepthMm=3000;s.screenWidthMm=600;s.viewingDistanceMm=600;s.physicalEyeSeparationMm=64;
    auto p=engine::stereoProjection(s,1.f,.6f);check(p.valid&&!p.limited,"keep FOV on screen");near(p.baseline,.32);near(p.convergence,3);
    s.keepFovConstraint=1;p=engine::stereoProjection(s,1.f,.6f);check(p.valid,"keep local scale");near(p.baseline,.032);near(p.convergence,.9/5.7);
    check(!engine::stereoProjection(s,1,0).valid,"invalid physical width");
    for(unsigned ipd:{0u,1u,100u}){
        s.physicalEyeSeparationMm=ipd;s.keepFovConstraint=0;s.viewingDistanceMm=279;
        check(s.valid(),"IPD endpoint rejected");
        p=engine::stereoProjection(s,1,.6f);check(p.valid,"IPD projection rejected");
        near(p.baseline,ipd*.001*3/.279);
        s.model=7;s.output=1;s.cameraEnabled=true;s.afwMode=3;
        auto c=pipeline::g6::cameraControl(s,7);
        check(c.enabled,"zero IPD disabled AFW");near(c.physical_ipd,ipd*.001);
    }
    s.physicalEyeSeparationMm=101;check(!s.valid(),"IPD over 100 accepted");
    using namespace pbz::stereo::vision;
    for(unsigned hz:{120u,180u,200u,240u}) {
        Cadence c{0,hz};check(c.OutputHz()==(hz==120?240:hz),"display mode");
        check(c.Eye(0)==0&&c.Eye(c.PairRefreshes()/2)==1&&c.PairStart(c.PairRefreshes()),"eye cadence");
        check(c.Blank(1,true)==(hz==120),"black frame cadence");
    }
    check(Cadence{1,120}.OutputHz()==240&&Cadence{1,120}.PairRefreshes()==2,"XPAND profile");
    near(ExposureTiming::Duration(100),500);near(ExposureTiming::Offset(-9000),-8000);
    std::cout<<"PASS projection, depth calibration, preference persistence, per-rate timing\n";
    QQmlEngine engine;engine.addImportPath(QStringLiteral(VEYRA_QML_DIR));
    QQmlComponent mock(&engine);
    mock.setData(R"(import QtQuick
QtObject {
 property var preferences: ({stereoOutput: 4, stereoModel: 7})
 property int displaySync: 2
 property int vrrState: 0
 property string vrrHint: ""
 property bool variableRefresh: false
 property string presentationStatus: "test"
 property string openXrStatus: "test"
 property int ps5DataMode: 0
 property string ps5ProPresetStatus: "test"
 property string ps5DataStatus: "test"
 property int dataRequests: 0
 property bool dataRequested: false
 function setPS5DataMode(enabled) { dataRequests++;dataRequested=enabled }
 property bool presentationOwned: false
 property int outputRateMode: 0
 property real outputCustomFps: 60
 function setPreference(key,value) { let p=Object.assign({},preferences);p[key]=value;preferences=p }
})",QUrl());
    std::unique_ptr<QObject> backend(mock.create());check(bool(backend),"QML mock");
    engine.rootContext()->setContextProperty("veyra",backend.get());
    unsigned errors=0;
    QObject::connect(&engine,&QQmlEngine::warnings,[&](const QList<QQmlError>& list){for(const auto& e:list){std::cerr<<e.toString().toStdString()<<"\n";++errors;}});
    QQmlComponent component(&engine,QUrl::fromLocalFile(QStringLiteral(VEYRA_QML_DIR)+"/Veyra/ExtraStereoRows.qml"));
    if(component.isError())for(const auto& e:component.errors())std::cerr<<e.toString().toStdString()<<"\n";
    std::unique_ptr<QObject> panel(component.create());check(bool(panel),"Stereo3D QML creation");
    QQmlComponent ps5Component(&engine,QUrl::fromLocalFile(QStringLiteral(VEYRA_QML_DIR)+"/Veyra/Ps5GameSettings.qml"));
    std::unique_ptr<QObject> ps5Card(ps5Component.create());check(bool(ps5Card),"PS5 settings card creation");
    check(!panel->findChild<QObject*>("ps5-data-mode-switch"),"PS5 control duplicated in stereo card");
    check(ps5Card->findChild<QObject*>("ps5-pro-rt-switch"),"PS5 preset and data mode share a card");
    auto* dataSwitch=ps5Card->findChild<QObject*>("ps5-data-mode-switch");check(dataSwitch,"UDP data switch");
    check(!dataSwitch->property("checked").toBool(),"actual data mode initially off");
    check(QMetaObject::invokeMethod(dataSwitch,"toggled",Q_ARG(bool,true)),"data mode click");
    check(backend->property("dataRequests").toInt()==1&&backend->property("dataRequested").toBool(),"one UDP request");
    check(!dataSwitch->property("checked").toBool(),"do not claim enabled before PS5 acknowledgement");
    backend->setProperty("ps5DataMode",1);app.processEvents();check(dataSwitch->property("checked").toBool(),"PS5 acknowledged enable");
    backend->setProperty("ps5DataMode",0);app.processEvents();check(!dataSwitch->property("checked").toBool(),"physical PS5 disable reflected");
    for(unsigned output=0;output<=4;++output)for(unsigned model:{0u,6u,7u})for(unsigned projection:{0u,5u})for(unsigned afw:{1u,5u,7u}) {
        QVariantMap v{{"stereoOutput",output},{"stereoModel",model},{"stereoProjection",projection},{"stereoVisionHz",240},{"stereoAfwMode",afw},{"stereoCameraEnabled",true}};
        backend->setProperty("preferences",v);app.processEvents();
        check(panel->property("stereoOutput").toUInt()==output,"QML output binding");
        check(panel->property("metric").toBool()==(model>=3),"QML physical control visibility");
    }
    check(errors==0,"QML binding warnings");
    std::cout<<"PASS Stereo3D QML all outputs, relative/metric/native depth, projection presets\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
