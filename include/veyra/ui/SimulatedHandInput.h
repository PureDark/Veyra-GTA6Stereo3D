#pragma once
#include "veyra/pipeline/SimulatedHands.h"
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPointer>
#include <QWindow>
namespace veyra::ui {
class SimulatedHandInput {
public:
    enum Result { Ignored,Consumed,Changed };
    ~SimulatedHandInput(){cancel();}
    void cancel(){end();contextClaimed_=false;}
    Result handle(QObject* watched,QEvent* event,bool enabled,bool typing){
        const auto type=event->type();
        if(!enabled||type==QEvent::ApplicationDeactivate||type==QEvent::WindowDeactivate){cancel();return Ignored;}
        auto* window=qobject_cast<QWindow*>(watched);if(!window)return Ignored;
        if(type==QEvent::KeyRelease&&static_cast<QKeyEvent*>(event)->key()==Qt::Key_Alt){end();return Ignored;}
        if((type==QEvent::ShortcutOverride||type==QEvent::KeyPress)&&!typing){
            auto* key=static_cast<QKeyEvent*>(event);
            if(key->modifiers()==Qt::AltModifier&&(key->key()==Qt::Key_H||key->key()==Qt::Key_R)){
                event->accept();
                if(type==QEvent::ShortcutOverride||key->isAutoRepeat())return Consumed;
                if(key->key()==Qt::Key_H)pipeline::simulatedHands().toggle();else pipeline::simulatedHands().reset();
                return Changed;
            }
        }
        if(type==QEvent::ContextMenu&&contextClaimed_){contextClaimed_=false;event->accept();return Consumed;}
        if(type==QEvent::MouseButtonPress||type==QEvent::MouseButtonDblClick){
            auto* mouse=static_cast<QMouseEvent*>(event);contextClaimed_=false;
            if(!typing&&alt(mouse->modifiers())&&(mouse->button()==Qt::LeftButton||mouse->button()==Qt::RightButton)){
                end();window_=window;button_=mouse->button();last_=mouse->globalPosition();contextClaimed_=button_==Qt::RightButton;
                if(QGuiApplication::platformName()!=QStringLiteral("offscreen"))grabbed_=window->setMouseGrabEnabled(true);
                event->accept();return Consumed;
            }
        }
        if(type==QEvent::MouseMove&&button_!=Qt::NoButton){
            auto* mouse=static_cast<QMouseEvent*>(event);
            if(!window_||!alt(mouse->modifiers())||!mouse->buttons().testFlag(button_)){end();return Ignored;}
            const auto delta=mouse->globalPosition()-last_;last_=mouse->globalPosition();
            pipeline::simulatedHands().drag(button_==Qt::RightButton,delta.x(),delta.y(),mouse->modifiers().testFlag(Qt::ShiftModifier));
            event->accept();return Changed;
        }
        if(type==QEvent::MouseButtonRelease&&static_cast<QMouseEvent*>(event)->button()==button_&&button_!=Qt::NoButton){end();event->accept();return Consumed;}
        return Ignored;
    }
private:
    static bool alt(Qt::KeyboardModifiers m){return m.testFlag(Qt::AltModifier)&&!m.testFlag(Qt::ControlModifier)&&!m.testFlag(Qt::MetaModifier);}
    void end(){if(window_&&grabbed_)window_->setMouseGrabEnabled(false);window_.clear();button_=Qt::NoButton;grabbed_=false;}
    QPointer<QWindow> window_;
    QPointF last_;
    Qt::MouseButton button_=Qt::NoButton;
    bool grabbed_=false,contextClaimed_=false;
};
}
