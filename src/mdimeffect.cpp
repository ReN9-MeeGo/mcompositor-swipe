#include <QGLShaderProgram>
#include <mcompositewindow.h>
#include <mcompositewindowgroup.h>
#include <mwindowpropertycache.h>
#include <mstatusbartexture.h>
#include "mdimeffect.h"
#include "mswipegestureextension.h"

void MDimEffect::setDim(qreal d)
{
    dim = d;
}

void MDimEffect::setSbDim(qreal d)
{
    sb_dim = d;
}

void MDimEffect::setSkipSbDim(bool skip)
{
    skip_sb_dim = skip;
}

qreal MDimEffect::dimFactor() const
{
    return dim;
}

qreal MDimEffect::sbDimFactor() const
{
    return sb_dim;
}

void MDimEffect::setStatusbarEnabled(bool enabled)
{
    statusbar_enabled = enabled;
}

void MDimEffect::setUniforms(QGLShaderProgram *program)
{
    static int prev_skip_dim = -1;
    static bool initialized = false;

    program->setUniformValue("dim_factor", uniform_dim);
    if (prev_skip_dim != skip_dim) {
        program->setUniformValue("skip_dim", skip_dim != 0);
        prev_skip_dim = skip_dim;
    }
    if (!initialized) {
        program->setUniformValue("color_key", QColor(8, 8, 16));
        program->setUniformValue("video_dim", 0);
        initialized = true;
    }
}

void MDimEffect::drawTexture(const QTransform &transform, const QRectF &drawRect,
                             qreal opacity)
{
    MStatusBarTexture *sbtex = ext->statusbarTexture();
    QRectF rect = drawRect;
    MCompositeWindow *cw = currentWindow();
    if (currentWindow() && currentWindow()->type() == MCompositeWindowGroup::Type)
        cw = ((MCompositeWindowGroup *)currentWindow())->topWindow();

    // leave out the status bar area, it is drawn separately below
    bool portrait = false;
    if (cw && cw->propertyCache() && cw->propertyCache()->statusbarGeometry().isValid()) {
        if (cw->propertyCache()->orientationAngle() % 180) {
            portrait = true;
            rect.setLeft(sbtex->portraitRect().height());
        } else
            rect.setTop(sbtex->landscapeRect().height());
    }

    bool blend = false;
    if (currentWindow() &&
        (currentWindow()->propertyCache()->hasAlphaAndIsNotOpaque()
         || currentWindow()->opacity() < 1.0)) {
        glEnable(GL_BLEND);
        blend = true;
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    } else {
        glClearColor(0, 0, 0, 0);
        glClear(GL_COLOR_BUFFER_BIT);
    }

    uniform_dim = dim;
    drawSource(transform, rect, opacity, true);
    uniform_dim = sb_dim;

    if (statusbar_enabled && currentWindow() && currentWindow()->propertyCache()) {
        skip_dim = skip_sb_dim;
        if (skip_sb_dim || sb_dim > 0.1) {
            glBindTexture(GL_TEXTURE_2D, sbtex->texture());
            if (!portrait)
                drawSource(QTransform(), sbtex->landscapeRect(),
                           skip_dim ? 1.0 : sb_dim, sbtex->landscapeTexCoords());
            else
                drawSource(ext->portraitTransform(), sbtex->portraitRect(),
                           skip_dim ? 1.0 : sb_dim, sbtex->portraitTexCoords());
        }
        skip_dim = false;
    }
    if (blend)
        glDisable(GL_BLEND);
}

MDimEffect::MDimEffect(MSwipeGestureExtension *extension)
    : MCompositeWindowShaderEffect(extension),
      dim(1.0), sb_dim(1.0),
      statusbar_enabled(false), skip_dim(false), skip_sb_dim(false),
      ext(extension)
{
    setActiveShaderFragment(loadDefaultShader());
}
