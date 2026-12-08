#include "veyra/engine/EngineController.h"
#include "veyra/ui/QmlPlayerBridge.h"
#include "veyra/RuntimePaths.h"
#include <QApplication>
#include <QQmlEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQuickItem>
#include <iostream>
#include <memory>
#include <windows.h>
int main(int argc,char** argv){
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX|SEM_NOOPENFILEERRORBOX);
    qputenv("QT_QPA_PLATFORM","offscreen");qputenv("QT_QUICK_BACKEND","software");
    QApplication app(argc,argv);auto controller=std::make_unique<veyra::engine::EngineController>();
    veyra::ui::QmlPlayerBridge bridge(*controller,veyra::runtime::localDataDirectory()/L"sharpen-ui-test");
    QQmlEngine engine;engine.addImportPath(QStringLiteral(VEYRA_QML_DIR));
    engine.rootContext()->setContextProperty("veyra",&bridge);
    unsigned errors=0;
    QObject::connect(&engine,&QQmlEngine::warnings,[&](const auto& list){for(const auto& e:list){std::cerr<<e.toString().toStdString()<<'\n';++errors;}});
    QQmlComponent component(&engine,QUrl::fromLocalFile(QStringLiteral(VEYRA_QML_DIR)+"/Veyra/SharpenEditor.qml"));
    if(component.isError()){for(const auto& e:component.errors())std::cerr<<e.toString().toStdString()<<'\n';return 2;}
    std::unique_ptr<QObject> editor(component.createWithInitialProperties({{"params",bridge.sharpenParams()}}));
    if(!editor)return 2;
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
    bridge.resetCurrentPage();ok&=!bridge.sharpenEnabled();
    std::cout<<"QML card / production bridge / 5 methods / controls / reset "<<(ok&&!errors?"PASS":"FAIL")<<std::endl;
    return ok&&!errors?0:1;
}
