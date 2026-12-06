#include <QtOpenGL>
#include <QDesktopWidget>
#include <mcompositemanager.h>
#include <mcompositewindow.h>
#include <mwindowpropertycache.h>
#include <mstatusbartexture.h>
#include "mdropshadoweffect.h"
#include "mswipegestureextension.h"

void MDropShadowEffect::drawTexture(const QTransform &transform, const QRectF &drawRect,
                                    qreal opacity)
{
    MStatusBarTexture *sbtex = ext->statusbarTexture();
    QRectF rect = drawRect;
    bool portrait = false;

    // The status bar is drawn separately, on top: leave its area out of the window.
    if (app_window && app_window->propertyCache() && statusbar_enabled) {
        portrait = app_window->propertyCache()->orientationAngle() % 180;
        if (portrait)
            rect.setLeft(sbtex->portraitRect().height());
        else
            rect.setTop(sbtex->landscapeRect().height());
    }

    bool blending = false;
    if (shadow_enabled && app_window) {
        MSwipeGestureExtension::SwipeDirection dir = shadow_dir;
        if (dir == MSwipeGestureExtension::NoSwipe)
            dir = ext->swipe_dir;
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glBindTexture(GL_TEXTURE_2D, shadows[dir].texture);

        // The shadow lies outside the edge facing away from the swipe and fades out over
        // the last 50 px before the window leaves the screen.
        qreal dx, dy, alpha;
        switch (dir) {
        case MSwipeGestureExtension::FromLeft:
            dx = -shadows[dir].rect.width() + rect.x();
            dy = 0;
            if (screen_w - 50 <= app_window->pos().x())
                alpha = (screen_w - app_window->pos().x()) / 50;
            else
                alpha = 1;
            break;
        case MSwipeGestureExtension::FromTop:
            dx = 0;
            dy = y_offset - shadows[dir].rect.height() + rect.y();
            if (screen_h - 50 <= app_window->pos().y())
                alpha = (screen_h - app_window->pos().y()) / 50;
            else
                alpha = 1;
            break;
        case MSwipeGestureExtension::FromRight:
            dx = rect.right();
            dy = 0;
            if (50 - screen_w >= app_window->pos().x())
                alpha = (screen_w + app_window->pos().x()) / 50;
            else
                alpha = 1;
            break;
        case MSwipeGestureExtension::FromBottom:
            dx = 0;
            dy = rect.bottom() - y_offset;
            if (50 - screen_h >= app_window->pos().y())
                alpha = (screen_h + app_window->pos().y()) / 50;
            else
                alpha = 1;
            break;
        default:
            dx = dy = 0;
            alpha = 1;
            break;
        }
        QTransform t(1, 0, 0, 0, 1, 0, dx, dy, 1);
        blending = true;
        drawSource(t, transform.mapRect(shadows[dir].rect), alpha);
    }

    // No status bar over an opaque, unscaled window that has moved off past it.
    bool show_sb = true;
    if (app_window && app_window->scale() == 1.0
        && !app_window->propertyCache()->hasAlphaAndIsNotOpaque()
        && !(app_window->opacity() < 1.0)) {
        if (portrait) {
            if (app_window->pos().x() < -sbtex->portraitRect().height())
                show_sb = false;
        } else if (app_window->pos().y() < -sbtex->landscapeRect().height()) {
            show_sb = false;
        }
    }
    if (show_sb && statusbar_enabled && sb_dim > 0.1 && app_window) {
        if (!blending && sb_dim < 1.0) {
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            blending = true;
        }
        glBindTexture(GL_TEXTURE_2D, sbtex->texture());
        if (portrait)
            drawSource(ext->portraitTransform(), sbtex->portraitRect(), sb_dim,
                       sbtex->portraitTexCoords());
        else
            drawSource(QTransform(), sbtex->landscapeRect(), sb_dim,
                       sbtex->landscapeTexCoords());
    }

    if (app_window && (app_window->propertyCache()->hasAlphaAndIsNotOpaque()
                       || app_window->opacity() < 1.0)) {
        if (!blending) {
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            blending = true;
        }
    } else if (blending) {
        glDisable(GL_BLEND);
        blending = false;
    }
    glBindTexture(GL_TEXTURE_2D, texture());
    uniform_dim = app_dim;
    skip_dim = video_dim = app_window && app_window->propertyCache()->videoOverlay();
    drawSource(transform, rect, opacity, true);
    skip_dim = true;
    video_dim = false;
    if (blending)
        glDisable(GL_BLEND);
}

MDropShadowEffect::MDropShadowEffect(MSwipeGestureExtension *extension)
    : MCompositeWindowShaderEffect(extension), ext(extension), shadow_enabled(false),
      statusbar_enabled(false), dim_shader(false), sb_dim(1), uniform_dim(1), app_dim(1),
      y_offset(0), app_window(0), shadow_dir(MSwipeGestureExtension::NoSwipe),
      skip_dim(0), video_dim(0)
{
    screen_h = QApplication::desktop()->height();
    screen_w = QApplication::desktop()->width();
}

void MDropShadowEffect::setAppDim(qreal d)
{
    app_dim = d;
    // Video overlays are blended by the hardware: dim them through their global alpha.
    if (appWindow() && appWindow()->propertyCache()->videoOverlay() > 0) {
        int a = appWindow()->propertyCache()->videoGlobalAlpha() * d;
        static_cast<MCompositeManager *>(qApp)->overrideGlobalAlpha(255, a);
    }
}

void MDropShadowEffect::useDimShader()
{
    dim_shader = true;
    setActiveShaderFragment(loadDimShader());
}

void MDropShadowEffect::enableDropShadow()
{
    shadow_enabled = true;
    genPrecomputedTexture(MSwipeGestureExtension::FromTop);
    genPrecomputedTexture(MSwipeGestureExtension::FromBottom);
    genPrecomputedTexture(MSwipeGestureExtension::FromLeft);
    genPrecomputedTexture(MSwipeGestureExtension::FromRight);
}

// A 22 px black gradient strip along the screen edge, darkest next to the window.
void MDropShadowEffect::genPrecomputedTexture(MSwipeGestureExtension::SwipeDirection dir)
{
    bool vertical = dir == MSwipeGestureExtension::FromTop
                    || dir == MSwipeGestureExtension::FromBottom;
    const uchar alpha[22] = { 123, 111, 99, 88, 79, 69, 61, 53, 46, 39, 33, 27,
                              23, 18, 14, 11, 8, 6, 4, 3, 1, 1 };
    QImage img(vertical ? screen_w : 22, vertical ? 22 : screen_h,
               QImage::Format_ARGB32_Premultiplied);

    int lines = 0, len = 0;
    bool reverse = true, rows = true;
    switch (dir) {
    case MSwipeGestureExtension::FromLeft:
        lines = img.width();
        len = img.height();
        rows = false;
        break;
    case MSwipeGestureExtension::FromTop:
        lines = img.height();
        len = img.width();
        reverse = false;
        break;
    case MSwipeGestureExtension::FromRight:
        lines = img.width();
        len = img.height();
        reverse = false;
        rows = false;
        break;
    case MSwipeGestureExtension::FromBottom:
        lines = img.height();
        len = img.width();
        break;
    default:
        break;
    }
    for (int i = 0; i < 22; ++i) {
        uchar a = reverse ? alpha[21 - i] : alpha[i];
        for (int j = 0; j < len; ++j) {
            if (rows)
                img.setPixel(j, i, qRgba(0, 0, 0, a));
            else
                img.setPixel(i, j, qRgba(0, 0, 0, a));
        }
    }
    Q_UNUSED(lines);

    QImage tex = QGLWidget::convertToGLFormat(img);
    glGenTextures(1, &shadows[dir].texture);
    glBindTexture(GL_TEXTURE_2D, shadows[dir].texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, tex.width(), tex.height(), 0, GL_RGBA,
                 GL_UNSIGNED_BYTE, tex.bits());
    shadows[dir].rect = tex.rect();
}

void MDropShadowEffect::setAppWindow(MCompositeWindow *window)
{
    app_window = window;
}

MDropShadowEffect::~MDropShadowEffect()
{
    if (shadow_enabled) {
        glDeleteTextures(1, &shadows[MSwipeGestureExtension::FromTop].texture);
        glDeleteTextures(1, &shadows[MSwipeGestureExtension::FromBottom].texture);
        glDeleteTextures(1, &shadows[MSwipeGestureExtension::FromLeft].texture);
        glDeleteTextures(1, &shadows[MSwipeGestureExtension::FromRight].texture);
    }
}

void MDropShadowEffect::setUniforms(QGLShaderProgram *program)
{
    static int prev_skip_dim = -1;
    static int prev_video_dim = -1;
    static bool initialized = false;

    if (!dim_shader)
        return;
    program->setUniformValue("dim_factor", uniform_dim);
    if (prev_skip_dim != skip_dim) {
        program->setUniformValue("skip_dim", skip_dim);
        prev_skip_dim = skip_dim;
    }
    if (prev_video_dim != video_dim) {
        program->setUniformValue("video_dim", video_dim);
        prev_video_dim = video_dim;
    }
    if (!initialized) {
        program->setUniformValue("color_key", QColor(8, 8, 16));
        initialized = true;
    }
}

void MDropShadowEffect::installEffect(MCompositeWindow *window)
{
    if (currentWindow())
        removeEffect(currentWindow());
    MCompositeWindowShaderEffect::installEffect(window);
}

MCompositeWindow *MDropShadowEffect::appWindow() const
{
    return app_window;
}

void MDropShadowEffect::setShadowDirection(MSwipeGestureExtension::SwipeDirection direction)
{
    shadow_dir = direction;
}

void MDropShadowEffect::setYOffset(int offset)
{
    y_offset = offset;
}

qreal MDropShadowEffect::appDimFactor() const
{
    return app_dim;
}

qreal MDropShadowEffect::sbDimFactor() const
{
    return sb_dim;
}

void MDropShadowEffect::setSbDim(qreal d)
{
    sb_dim = d;
}

void MDropShadowEffect::setStatusbarEnabled(bool enabled)
{
    statusbar_enabled = enabled;
}
