#pragma once

#include "player/MpvController.h"

#include <QPointer>
#include <QQuickFramebufferObject>

#include <memory>
#include <mutex>

namespace relay::player {

struct RenderCallbackGuard {
    std::mutex mutex;
    QPointer<class MpvItem> item;
    bool alive = true;
};

/// Embedded QML video surface rendering libmpv via OpenGL QQuickFramebufferObject.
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

signals:
    void controllerChanged();

private:
    QPointer<MpvController> controller_;
    std::shared_ptr<RenderCallbackGuard> guard_;
};

} // namespace relay::player
