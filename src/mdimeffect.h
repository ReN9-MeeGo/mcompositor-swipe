#ifndef MDIMEFFECT_H
#define MDIMEFFECT_H

#include <mcompositewindowshadereffect.h>

class MSwipeGestureExtension;
class QGLShaderProgram;

// Dims the desktop (home) window while an application is swiped over it, and
// draws the shared status bar texture on top of it.
class MDimEffect : public MCompositeWindowShaderEffect
{
    Q_OBJECT
    Q_PROPERTY(qreal dimFactor READ dimFactor WRITE setDim)
    Q_PROPERTY(qreal sbDimFactor READ sbDimFactor WRITE setSbDim)
    friend class MSwipeGestureExtension;

public:
    MDimEffect(MSwipeGestureExtension *extension);

    GLuint loadDefaultShader();     // defined in mswipegestureextension.cpp
    void setDim(qreal d);
    void setSbDim(qreal d);
    void setSkipSbDim(bool skip);
    qreal dimFactor() const;
    qreal sbDimFactor() const;
    void setStatusbarEnabled(bool enabled);

protected:
    void setUniforms(QGLShaderProgram *program);
    void drawTexture(const QTransform &transform, const QRectF &drawRect, qreal opacity);

private:
    GLfloat unknown[4];             // 0x0c..0x1b: never touched by this library
    qreal dim;                      // 0x1c
    qreal sb_dim;                   // 0x20
    qreal uniform_dim;              // 0x24: value of "dim_factor" for the current pass
    bool statusbar_enabled;         // 0x28
    uchar skip_dim;                  // 0x29: value of "skip_dim" for the current pass
    bool skip_sb_dim;               // 0x2a
    MSwipeGestureExtension *ext;    // 0x2c
};

#endif
