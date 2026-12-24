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

class MpvRenderer final : public QQuickFramebufferObject::Renderer {
public:
    explicit MpvRenderer(std::shared_ptr<RenderCallbackGuard> guard)
        : guard_(std::move(guard)) {}

    ~MpvRenderer() override {
        freeRenderContext();
    }

    QOpenGLFramebufferObject *createFramebufferObject(const QSize &size) override {
        ensureRenderContext();
        return new QOpenGLFramebufferObject(size);
    }

    void synchronize(QQuickFramebufferObject *fboItem) override {
        auto *item = static_cast<MpvItem *>(fboItem);
        MpvController *ctrl = item ? item->controller() : nullptr;
        mpv_handle *nextMpv = ctrl ? ctrl->handle() : nullptr;
        if (nextMpv != mpv_) {
            freeRenderContext();
            mpv_ = nextMpv;
        }
        ensureRenderContext();
    }

    void render() override {
        if (!renderCtx_) return;

        mpv_render_context_update(renderCtx_);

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
        mpv_render_context_render(renderCtx_, params);
        QQuickOpenGLUtils::resetOpenGLState();
    }

private:
    void ensureRenderContext() {
        if (renderCtx_ || !mpv_ || !QOpenGLContext::currentContext()) {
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

        const int rc = mpv_render_context_create(&renderCtx_, mpv_, params);
        if (rc < 0) {
            qCCritical(relayMpv) << "mpv_render_context_create() failed:" << mpv_error_string(rc);
            renderCtx_ = nullptr;
            return;
        }

        mpv_render_context_set_update_callback(renderCtx_, &onMpvRenderUpdate, guard_.get());
    }

    void freeRenderContext() {
        if (renderCtx_) {
            mpv_render_context_set_update_callback(renderCtx_, nullptr, nullptr);
            mpv_render_context_free(renderCtx_);
            renderCtx_ = nullptr;
        }
    }

    std::shared_ptr<RenderCallbackGuard> guard_;
    mpv_handle *mpv_ = nullptr;
    mpv_render_context *renderCtx_ = nullptr;
};

} // namespace

MpvItem::MpvItem(QQuickItem *parent)
    : QQuickFramebufferObject(parent)
    , guard_(std::make_shared<RenderCallbackGuard>()) {
    guard_->item = this;
    setTextureFollowsItemSize(true);
    setAcceptHoverEvents(true);
}

MpvItem::~MpvItem() {
    std::lock_guard<std::mutex> lock(guard_->mutex);
    guard_->alive = false;
    guard_->item.clear();
}

QQuickFramebufferObject::Renderer *MpvItem::createRenderer() const {
    return new MpvRenderer(guard_);
}

void MpvItem::setController(MpvController *controller) {
    if (controller_ == controller) return;
    controller_ = controller;
    emit controllerChanged();
    update();
}

} // namespace relay::player
