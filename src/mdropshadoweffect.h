#ifndef MDROPSHADOWEFFECT_H
#define MDROPSHADOWEFFECT_H

#include <QPointer>
#include <QRect>
#include <mcompositewindowshadereffect.h>
#include "mswipegestureextension.h"

class QGLShaderProgram;

// Effect on the swiped application window: draws a precomputed shadow along the window
// edge that leads the swipe, the shared status bar on top of the window, and the window
// itself (optionally through the dim shader).
class MDropShadowEffect : public MCompositeWindowShaderEffect
{
    Q_OBJECT
    Q_PROPERTY(qreal appDimFactor READ appDimFactor WRITE setAppDim)
    Q_PROPERTY(qreal sbDimFactor READ sbDimFactor WRITE setSbDim)
    friend class MSwipeGestureExtension;

public:
    MDropShadowEffect(MSwipeGestureExtension *extension);
    ~MDropShadowEffect();

    GLuint loadDimShader();     // defined in mswipegestureextension.cpp
    void useDimShader();
    void enableDropShadow();
    void installEffect(MCompositeWindow *window);
    void setAppWindow(MCompositeWindow *window);
    MCompositeWindow *appWindow() const;
    void setShadowDirection(MSwipeGestureExtension::SwipeDirection direction);
    void setYOffset(int offset);
    void setAppDim(qreal d);
    qreal appDimFactor() const;
    void setSbDim(qreal d);
    qreal sbDimFactor() const;
    void setStatusbarEnabled(bool enabled);

protected:
    void drawTexture(const QTransform &transform, const QRectF &drawRect, qreal opacity);
    void setUniforms(QGLShaderProgram *program);

private:
    void genPrecomputedTexture(MSwipeGestureExtension::SwipeDirection direction);

    struct Shadow {
        GLuint texture;
        QRect rect;
    } shadows[4];                           // 0x0c, by SwipeDirection
    MSwipeGestureExtension *ext;            // 0x5c
    bool shadow_enabled;                    // 0x60 enableDropShadow() made the textures
    bool statusbar_enabled;                 // 0x61
    bool dim_shader;                        // 0x62 useDimShader()
    qreal sb_dim;                           // 0x64
    qreal uniform_dim;                      // 0x68 "dim_factor" for the current pass
    qreal app_dim;                          // 0x6c
    int y_offset;                           // 0x70 top/bottom shadows are moved by this
    QPointer<MCompositeWindow> app_window;  // 0x74
    MSwipeGestureExtension::SwipeDirection shadow_dir;  // 0x78 NoSwipe: the current swipe's
    int unused_7c;                          // 0x7c never touched by this library
    int screen_h;                           // 0x80
    int screen_w;                           // 0x84
    uchar skip_dim;                         // 0x88 "skip_dim" for the current pass
    uchar video_dim;                        // 0x89 "video_dim" for the current pass
};

#endif
