#include "player/MpvItem.h"
#include "core/Log.h"

#include <mpv/client.h>
#include <mpv/render.h>
#include <mpv/render_gl.h>

#include <QMetaObject>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QQuickOpenGLUtils>
#include <QQuickWindow>
#include <QRunnable>

namespace relay::player {
namespace {

void *getProcAddress(void *, const char *name) {
    QOpenGLContext *ctx = QOpenGLContext::currentContext();
    if (!ctx) return nullptr;
    return reinterpret_cast<void *>(ctx->getProcAddress(QByteArray(name)));
}

void onMpvRenderUpdate(void *ctx) {
    auto *guard = static_cast<RenderCallbackGuard *>(ctx);
    std::lock_guard<std::mutex> lock(guard->mutex);
    if (!guard->alive || !guard->item) return;

    MpvItem *item = guard->item.data();
    QMetaObject::invokeMethod(item, &QQuickFramebufferObject::update, Qt::QueuedConnection);
}

void freeRenderContextLocked(MpvRenderState *state) {
    if (state && state->renderCtx) {
        mpv_render_context_set_update_callback(state->renderCtx, nullptr, nullptr);
        mpv_render_context_free(state->renderCtx);
        state->renderCtx = nullptr;
    }
}

void notifyControllerReleased(const QPointer<MpvController> &ctrl) {
    if (!ctrl) return;
    QMetaObject::invokeMethod(ctrl.data(), "onRenderContextReleased", Qt::QueuedConnection);
}

class ReleaseRenderContextJob final : public QRunnable {
public:
    explicit ReleaseRenderContextJob(std::shared_ptr<MpvRenderState> state)
        : state_(std::move(state)) {}

    ~ReleaseRenderContextJob() override {
        if (!notified_ && state_) {
            QPointer<MpvController> ctrl;
            {
                std::lock_guard<std::mutex> lock(state_->renderMutex);
                state_->releaseDispatched = false;
                ctrl = state_->controller;
            }
            notifyControllerReleased(ctrl);
        }
    }

    void run() override {
        QPointer<MpvController> ctrl;
        if (state_) {
            std::lock_guard<std::mutex> lock(state_->renderMutex);
            freeRenderContextLocked(state_.get());
            state_->boundMpv = nullptr;
            state_->releaseDispatched = false;
            ctrl = state_->controller;
        }
        notified_ = true;
        notifyControllerReleased(ctrl);
    }

private:
    std::shared_ptr<MpvRenderState> state_;
    bool notified_ = false;
};

class MpvRenderer final : public QQuickFramebufferObject::Renderer {
public:
    MpvRenderer(std::shared_ptr<RenderCallbackGuard> guard, std::shared_ptr<MpvRenderState> state)
        : guard_(std::move(guard))
        , state_(std::move(state)) {}

    ~MpvRenderer() override {
        QPointer<MpvController> ctrl;
        bool hadCtx = false;
        if (state_) {
            std::lock_guard<std::mutex> lock(state_->renderMutex);
            hadCtx = (state_->renderCtx != nullptr);
            freeRenderContextLocked(state_.get());
            state_->boundMpv = nullptr;
            state_->releaseDispatched = false;
            ctrl = state_->controller;
        }
        if (hadCtx) {
            notifyControllerReleased(ctrl);
        }
    }

    QOpenGLFramebufferObject *createFramebufferObject(const QSize &size) override {
        if (state_) {
            std::lock_guard<std::mutex> lock(state_->renderMutex);
            ensureRenderContextLocked();
        }
        return new QOpenGLFramebufferObject(size);
    }

    void synchronize(QQuickFramebufferObject *fboItem) override {
        auto *item = static_cast<MpvItem *>(fboItem);
        MpvController *ctrl = item ? item->controller() : nullptr;
        if (!state_) return;

        std::lock_guard<std::mutex> lock(state_->renderMutex);
        mpv_handle *nextMpv = (ctrl && state_->allowCreate) ? ctrl->handle() : nullptr;
        if (nextMpv != state_->boundMpv) {
            freeRenderContextLocked(state_.get());
            state_->boundMpv = nextMpv;
        }
        ensureRenderContextLocked();
    }

    void render() override {
        mpv_render_context *ctx = nullptr;
        if (state_) {
            std::lock_guard<std::mutex> lock(state_->renderMutex);
            if (state_->allowCreate) {
                ctx = state_->renderCtx;
            }
        }
        if (!ctx) return;

        mpv_render_context_update(ctx);

        QOpenGLFramebufferObject *fbo = framebufferObject();
        if (!fbo) return;

        mpv_opengl_fbo mpfbo{
            .fbo = static_cast<int>(fbo->handle()),
            .w = fbo->width(),
            .h = fbo->height(),
            .internal_format = 0,
        };
        // QQuickFramebufferObject (mirrorVertically=false) expects standard bottom-up OpenGL FBO orientation.
        int flipY = 0;
        mpv_render_param params[] = {
            {MPV_RENDER_PARAM_OPENGL_FBO, &mpfbo},
            {MPV_RENDER_PARAM_FLIP_Y, &flipY},
            {MPV_RENDER_PARAM_INVALID, nullptr},
        };
        mpv_render_context_render(ctx, params);
        QQuickOpenGLUtils::resetOpenGLState();
    }

private:
    void ensureRenderContextLocked() {
        if (!state_ || state_->renderCtx || !state_->allowCreate || !state_->boundMpv ||
            !QOpenGLContext::currentContext()) {
            return;
        }

        mpv_opengl_init_params glInit{
            .get_proc_address = &getProcAddress,
            .get_proc_address_ctx = nullptr,
        };
        int advanced = 1;
        mpv_render_param params[] = {
            {MPV_RENDER_PARAM_API_TYPE, const_cast<char *>(MPV_RENDER_API_TYPE_OPENGL)},
            {MPV_RENDER_PARAM_OPENGL_INIT_PARAMS, &glInit},
            {MPV_RENDER_PARAM_ADVANCED_CONTROL, &advanced},
            {MPV_RENDER_PARAM_INVALID, nullptr},
        };

        mpv_render_context *ctx = nullptr;
        const int rc = mpv_render_context_create(&ctx, state_->boundMpv, params);
        if (rc < 0) {
            qCCritical(relayMpv) << "mpv_render_context_create() failed:" << mpv_error_string(rc);
            return;
        }

        state_->renderCtx = ctx;
        mpv_render_context_set_update_callback(state_->renderCtx, &onMpvRenderUpdate, guard_.get());
    }

    std::shared_ptr<RenderCallbackGuard> guard_;
    std::shared_ptr<MpvRenderState> state_;
};

}

bool MpvRenderState::hasActiveRenderContext() const {
    std::lock_guard<std::mutex> lock(renderMutex);
    return renderCtx != nullptr;
}

bool MpvRenderState::dispatchRelease(bool disallowCreate) {
    QPointer<QQuickWindow> targetWin;
    bool hasCtx = false;
    {
        std::lock_guard<std::mutex> lock(renderMutex);
        if (disallowCreate) {
            allowCreate = false;
        }
        hasCtx = (renderCtx != nullptr);
        if (hasCtx && !releaseDispatched) {
            QQuickWindow *candidate = (itemAlive && item && item->window()) ? item->window() : window.data();
            if (candidate && candidate->isSceneGraphInitialized()) {
                releaseDispatched = true;
                targetWin = candidate;
            }
        }
    }
    if (targetWin) {
        targetWin->scheduleRenderJob(new ReleaseRenderContextJob(shared_from_this()),
                                     QQuickWindow::BeforeSynchronizingStage);
        targetWin->update();
    }
    return hasCtx;
}

bool MpvRenderState::prepareForMpvDestroy() {
    return dispatchRelease(true);
}

void MpvRenderState::resumeAfterMpvRecreate() {
    QPointer<MpvItem> target;
    {
        std::lock_guard<std::mutex> lock(renderMutex);
        allowCreate = true;
        if (itemAlive && item) {
            target = item;
        }
    }
    if (target) {
        target->update();
    }
}

MpvItem::MpvItem(QQuickItem *parent)
    : QQuickFramebufferObject(parent)
    , guard_(std::make_shared<RenderCallbackGuard>())
    , state_(std::make_shared<MpvRenderState>()) {
    guard_->item = this;
    state_->item = this;
    setTextureFollowsItemSize(true);
    setAcceptHoverEvents(true);
}

MpvItem::~MpvItem() {
    {
        std::lock_guard<std::mutex> lock(guard_->mutex);
        guard_->alive = false;
        guard_->item.clear();
    }
    bool hasCtx = false;
    {
        std::lock_guard<std::mutex> lock(state_->renderMutex);
        state_->itemAlive = false;
        state_->item.clear();
        state_->allowCreate = false;
        hasCtx = (state_->renderCtx != nullptr);
    }
    if (hasCtx) {
        state_->dispatchRelease(false);
    } else if (controller_) {
        controller_->unregisterRenderHost(state_.get());
    }
}

QQuickFramebufferObject::Renderer *MpvItem::createRenderer() const {
    return new MpvRenderer(guard_, state_);
}

void MpvItem::itemChange(ItemChange change, const ItemChangeData &value) {
    QQuickFramebufferObject::itemChange(change, value);
    if (change == ItemSceneChange) {
        if (value.window) {
            std::lock_guard<std::mutex> lock(state_->renderMutex);
            state_->window = value.window;
        } else {
            state_->dispatchRelease(false);
        }
    }
}

void MpvItem::releaseResources() {
    QQuickFramebufferObject::releaseResources();
    state_->dispatchRelease(false);
}

void MpvItem::setController(MpvController *controller) {
    if (controller_ == controller) return;
    if (controller_) {
        controller_->unregisterRenderHost(state_.get());
    }
    controller_ = controller;
    {
        std::lock_guard<std::mutex> lock(state_->renderMutex);
        state_->controller = controller;
    }
    if (controller_) {
        controller_->registerRenderHost(state_);
    }
    emit controllerChanged();
    update();
}

}
