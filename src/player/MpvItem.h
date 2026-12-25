#pragma once

#include "player/MpvController.h"

#include <QPointer>
#include <QQuickFramebufferObject>
#include <QQuickWindow>

#include <memory>
#include <mutex>

struct mpv_render_context;

namespace relay::player {

struct RenderCallbackGuard {
    std::mutex mutex;
    QPointer<class MpvItem> item;
    bool alive = true;
};

struct MpvRenderState final : public MpvRenderHost, public std::enable_shared_from_this<MpvRenderState> {
    mutable std::mutex renderMutex;
    QPointer<MpvItem> item;
    QPointer<MpvController> controller;
    QPointer<QQuickWindow> window;
    bool itemAlive = true;
    bool allowCreate = true;
    bool releaseDispatched = false;
    mpv_handle *boundMpv = nullptr;
    mpv_render_context *renderCtx = nullptr;

    bool hasActiveRenderContext() const override;
    bool prepareForMpvDestroy() override;
    void resumeAfterMpvRecreate() override;
    bool dispatchRelease(bool disallowCreate);
};

class MpvItem : public QQuickFramebufferObject {
    Q_OBJECT
    Q_PROPERTY(relay::player::MpvController *controller READ controller WRITE setController NOTIFY controllerChanged)

public:
    explicit MpvItem(QQuickItem *parent = nullptr);
    ~MpvItem() override;

    Renderer *createRenderer() const override;

    MpvController *controller() const { return controller_; }
    void setController(MpvController *controller);

    std::shared_ptr<RenderCallbackGuard> callbackGuard() const { return guard_; }
    std::shared_ptr<MpvRenderState> renderState() const { return state_; }

signals:
    void controllerChanged();

protected:
    void itemChange(ItemChange change, const ItemChangeData &value) override;
    void releaseResources() override;

private:
    QPointer<MpvController> controller_;
    std::shared_ptr<RenderCallbackGuard> guard_;
    std::shared_ptr<MpvRenderState> state_;
};

}
