#include "veyra/engine/EngineController.h"
#include "veyra/ui/QmlPlayerBridge.h"
#include "veyra/RuntimePaths.h"
#include <QApplication>
#include <QQmlEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QMouseEvent>
#include <QKeyEvent>
#include <stdexcept>
#include "veyra/pipeline/SimulatedVrik.h"
#include <iostream>
#include <memory>
#include <windows.h>
int main(int argc,char** argv){
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX|SEM_NOOPENFILEERRORBOX);
    qputenv("QT_QPA_PLATFORM","offscreen");qputenv("QT_QUICK_BACKEND","software");
    QApplication app(argc,argv);auto controller=std::make_unique<veyra::engine::EngineController>();
    veyra::ui::QmlPlayerBridge bridge(*controller,veyra::runtime::localDataDirectory()/L"native-extra-ui-test");
    QQmlEngine engine;engine.addImportPath(QStringLiteral(VEYRA_QML_DIR));
    engine.rootContext()->setContextProperty("veyra",&bridge);
    unsigned errors=0;
    QObject::connect(&engine,&QQmlEngine::warnings,[&](const auto& list){for(const auto& e:list){std::cerr<<e.toString().toStdString()<<'\n';++errors;}});
    QQmlComponent component(&engine,QUrl::fromLocalFile(QStringLiteral(VEYRA_QML_DIR)+"/Veyra/ProPage.qml"));
    if(component.isError()){for(const auto& e:component.errors())std::cerr<<e.toString().toStdString()<<'\n';return 2;}
    std::unique_ptr<QObject> page(component.create());if(!page)return 2;
    page->setProperty("tab","extra");app.processEvents();
    auto* extra=page->findChild<QObject*>("extra-functions-tab");
    if(!extra||!extra->findChild<QObject*>("native-dlss-card")||!extra->findChild<QObject*>("extra-stereo-card")||!extra->findChild<QObject*>("list-sharpen-stage"))return 3;
    auto* xr=extra->findChild<QObject*>("pd-openxr-card",Qt::FindDirectChildrenOnly);
    if(!xr||!xr->findChild<QObject*>("pd-openxr-enable"))return 10;
    if(bridge.preferences().value("stereoOpenXr",false).toBool()||
       !bridge.setPreference("stereoOpenXr",true)||!bridge.preferences().value("stereoOpenXr").toBool()||
       !bridge.setPreference("stereoOpenXr",false))return 11;
    auto* fg=extra->findChild<QObject*>("pd-framegen-card",Qt::FindDirectChildrenOnly);
    if(!fg||!extra->findChild<QObject*>("extra-stereo-card",Qt::FindDirectChildrenOnly)||
       !fg->findChild<QObject*>("pd-framegen-enable"))return 8;
    auto* multiplier=fg->findChild<QObject*>("pd-framegen-multiplier");
    if(!multiplier || !bridge.setPreference("stereoPdFgBackend",1) || !bridge.setPreference("stereoPdFgMultiplier",6)
       || bridge.setPreference("stereoPdFgMultiplier",7) || multiplier->property("value").toString()!="6×")return 9;
    if(!bridge.setPreference("stereoPdFgBackend",2)||multiplier->property("value").toString()!="2×"
       || !bridge.setPreference("stereoPdFgBackend",3)||multiplier->property("value").toString()!="6×")return 9;
    if(bridge.preferences().value("stereoPdFrameGeneration",false).toBool() || !bridge.setPreference("stereoPdFrameGeneration",true) || !bridge.preferences().value("stereoPdFrameGeneration").toBool() || !bridge.setPreference("stereoPdFrameGeneration",false))return 7;
    if(!bridge.setPreference("nativeDlssEnabled",true)||!bridge.setPreference("nativeDlssModel",2)||bridge.setPreference("nativeDlssModel",3))return 4;
    bool cameraOk=bridge.setPreference("stereoModel",7)&&bridge.setPreference("stereoOutput",1)&&bridge.setPreference("stereoCameraEnabled",true)&&
        bridge.setPreference("stereoCameraAddress","192.0.2.1")&&bridge.setPreference("stereoCameraPort",51826)&&!bridge.setPreference("stereoCameraPort",65536);
    for(int projection:{0,1,4,5}){
        cameraOk&=bridge.setPreference("stereoProjection",projection);
        for(int mode=0;mode<4;++mode){cameraOk&=bridge.setPreference("stereoAfwMode",mode);app.processEvents();}
    }
    cameraOk&=bridge.setPreference("stereoCameraFovOffset",30)&&!bridge.setPreference("stereoCameraFovOffset",46);
    cameraOk&=bridge.setPreference("stereoAfwDebug",true)&&bridge.preferences().value("stereoAfwDebug").toBool();
    cameraOk&=bridge.setPreference("stereoAfwClearBeforeWarp",true)&&bridge.preferences().value("stereoAfwClearBeforeWarp").toBool();
    cameraOk&=!bridge.preferences().value("stereoAfwEdgeSnap",false).toBool();
    cameraOk&=bridge.setPreference("stereoAfwEdgeSnap",true)&&bridge.preferences().value("stereoAfwEdgeSnap").toBool();
    cameraOk&=bridge.setPreference("stereoAfwEdgeSnap",false)&&!bridge.preferences().value("stereoAfwEdgeSnap").toBool();
    cameraOk&=bridge.setPreference("stereoAfwIgnoreMotion",250)&&!bridge.setPreference("stereoAfwIgnoreMotion",9)&&!bridge.setPreference("stereoAfwIgnoreMotion",10001);
    if(!cameraOk)return 5;
    if(!extra->findChild<QObject*>("stereo-simulated-hmd-enable")||!extra->findChild<QObject*>("stereo-simulated-hmd-profile")||
        !extra->findChild<QObject*>("stereo-simulated-hmd-motion"))return 12;
    if(!bridge.setPreference("stereoSimulatedHmd",true)||bridge.preferences().value("stereoOpenXr").toBool()||
        !bridge.setPreference("stereoSimulatedHmdProfile",1)||bridge.setPreference("stereoSimulatedHmdProfile",2)||
        !bridge.setPreference("stereoSimulatedHmdMotion",3)||bridge.setPreference("stereoSimulatedHmdMotion",4)||
        !bridge.setPreference("stereoAfwMode",5)||bridge.preferences().value("stereoAfwMode").toInt()!=5)return 13;
    if(!bridge.setPreference("stereoSimulatedHmd",false)||!bridge.setPreference("stereoSimulatedHmd",true)||
       bridge.preferences().value("stereoAfwMode").toInt()!=5)return 15;
    app.processEvents();
    if(!bridge.setPreference("stereoOpenXr",true)||bridge.preferences().value("stereoSimulatedHmd").toBool()||
        !bridge.setPreference("stereoSimulatedHmd",true)||bridge.preferences().value("stereoOpenXr").toBool()||
        !bridge.setPreference("stereoSimulatedHmd",false))return 14;
    QQmlComponent editorComponent(&engine,QUrl::fromLocalFile(QStringLiteral(VEYRA_QML_DIR)+"/Veyra/SharpenEditor.qml"));
    std::unique_ptr<QObject> editor(editorComponent.createWithInitialProperties({{"params",bridge.sharpenParams()}}));if(!editor)return 2;
    bool ok=bridge.setSharpenParameter("enabled",1)&&bridge.sharpenEnabled();
    for(unsigned m=0;m<5;++m){
        ok&=bridge.setSharpenParameter("method",m);
        editor->setProperty("params",bridge.sharpenParams());app.processEvents();
        ok&=editor->findChild<QObject*>("sharpen-method")!=nullptr;
        const auto params=bridge.sharpenParams();
        ok&=params.value("method").toUInt()==m;
        for(const auto& p:params.value("parameters").toList()){
            const auto v=p.toMap();ok&=bridge.setSharpenParameter(v.value("key").toString(),v.value("maximum").toDouble());
        }
        for(unsigned pos=0;pos<2;++pos){ok&=bridge.setSharpenParameter("position",pos);ok&=bridge.sharpenParams().value("position").toUInt()==pos;}
    }
    {
        using namespace veyra::pipeline;
        auto require=[](bool value,const char* why){if(!value)throw std::runtime_error(why);};
        require(bridge.setPreference("stereoModel",7)&&bridge.setPreference("stereoOutput",1)&&
            bridge.setPreference("stereoCameraEnabled",true)&&bridge.setPreference("stereoSimulatedHmd",true)&&
            bridge.setPreference("stereoSimulatedVrik",true),"hand input preferences");
        require(extra->findChild<QObject*>("stereo-simulated-hands-row")!=nullptr,"hand control QML");
        bridge.resumeSimulatedHands();if(simulatedHands().state().selected)bridge.switchSimulatedHand();
        SimulatedHmd hmd;SimulatedHmdSettings settings{true,0,0,64,0,true};auto views=hmd.locate(settings,1000000);
        g6a_control control{};control.enabled=control.head_valid=1;control.client_time=1000000;
        const auto original=simulatedBody(control,views,settings);
        QQuickWindow handWindow;handWindow.show();handWindow.requestActivate();app.processEvents();
        auto mouse=[&](QEvent::Type type,QPointF p,Qt::MouseButton button,Qt::MouseButtons buttons,Qt::KeyboardModifiers mods){
            QMouseEvent event(type,p,p,button,buttons,mods);QCoreApplication::sendEvent(&handWindow,&event);};
        auto key=[&](int code,bool repeat=false){QKeyEvent event(QEvent::KeyPress,code,Qt::AltModifier,QString(),repeat);QCoreApplication::sendEvent(&handWindow,&event);};
        auto closeEnough=[&](float a,float b){require(std::abs(a-b)<.00001f,"hand drag displacement");};
        mouse(QEvent::MouseButtonPress,{100,100},Qt::LeftButton,Qt::LeftButton,Qt::AltModifier);
        mouse(QEvent::MouseMove,{150,80},Qt::NoButton,Qt::LeftButton,Qt::AltModifier);
        mouse(QEvent::MouseButtonRelease,{150,80},Qt::LeftButton,Qt::NoButton,Qt::AltModifier);
        auto moved=simulatedBody(control,views,settings);require(g6v_tracking_valid(&moved),"manual wire validity");
        closeEnough(moved.pose[1].position[0],original.pose[1].position[0]+.05f);
        closeEnough(moved.pose[1].position[1],original.pose[1].position[1]+.02f);
        closeEnough(moved.pose[1].position[2],original.pose[1].position[2]);
        require(!memcmp(&moved.pose[2],&original.pose[2],sizeof(g6v_tracking_pose)),"other hand moved");
        settings.motion=3;control.client_time=3000000;auto held=simulatedBody(control,views,settings);
        require(!memcmp(moved.pose+1,held.pose+1,2*sizeof(g6v_tracking_pose)),"automatic motion overwrote manual targets");
        key(Qt::Key_H);key(Qt::Key_H,true);require(simulatedHands().state().selected==1,"hand switch/repeat");
        mouse(QEvent::MouseButtonPress,{100,100},Qt::RightButton,Qt::RightButton,Qt::AltModifier);
        mouse(QEvent::MouseMove,{150,50},Qt::NoButton,Qt::RightButton,Qt::AltModifier|Qt::ShiftModifier);
        mouse(QEvent::MouseButtonRelease,{150,50},Qt::RightButton,Qt::NoButton,Qt::AltModifier);
        auto right=simulatedHands().state();closeEnough(right.pose[1].position[0],moved.pose[2].position[0]+.01f);
        closeEnough(right.pose[1].position[1],moved.pose[2].position[1]);closeEnough(right.pose[1].position[2],moved.pose[2].position[2]-.01f);
        require(!memcmp(&right.pose[0],&moved.pose[1],sizeof(g6v_tracking_pose)),"left hand changed while right selected");
        key(Qt::Key_R);auto reset=simulatedHands().state();auto neutral=SimulatedHands::neutral(1);
        require(!memcmp(&reset.pose[1],&neutral,sizeof(neutral)),"hand reset");
        mouse(QEvent::MouseButtonPress,{0,0},Qt::LeftButton,Qt::LeftButton,Qt::AltModifier);
        QEvent deactivate(QEvent::ApplicationDeactivate);QCoreApplication::sendEvent(&app,&deactivate);
        mouse(QEvent::MouseMove,{500,500},Qt::NoButton,Qt::LeftButton,Qt::AltModifier);
        auto cancelled=simulatedHands().state();require(!memcmp(cancelled.pose.data(),reset.pose.data(),sizeof(reset.pose)),"focus loss left drag active");
        bridge.setPreference("stereoSimulatedVrik",false);key(Qt::Key_H);
        require(simulatedHands().state().selected==1,"disabled VRIK captured shortcut");
        bridge.setPreference("stereoSimulatedVrik",true);
        QQmlComponent editor(&engine);editor.setData("import QtQuick; TextInput { focus: true; width: 100; height: 30 }",QUrl());
        std::unique_ptr<QObject> input(editor.create());auto* text=qobject_cast<QQuickItem*>(input.get());require(text!=nullptr,"text focus fixture");
        text->setParentItem(handWindow.contentItem());handWindow.requestActivate();text->forceActiveFocus();app.processEvents();
        key(Qt::Key_H);require(simulatedHands().state().selected==1,"typing captured hand shortcut");
        text->setParentItem(nullptr);input.reset();
        bridge.resumeSimulatedHands();require(!simulatedHands().state().manual,"resume automatic");
        std::cout<<"PASS real bridge hand controls: XY/XZ mouse drag, fine movement, switch/repeat, reset, manual hold, disabled/focus/typing gates\n";
    }

    bridge.resetCurrentPage();ok&=!bridge.sharpenEnabled();
    std::cout<<"Extra tab / real bridge / native DLSS controls / stereo / sharpening "<<(ok&&!errors?"PASS":"FAIL")<<std::endl;
    return ok&&!errors?0:1;
}
