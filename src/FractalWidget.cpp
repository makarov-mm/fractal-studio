#include "FractalWidget.h"

#include <QEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QWheelEvent>

#include <cmath>

namespace fr {

FractalWidget::FractalWidget(QWidget *parent)
    : QWidget(parent)
{
    setMinimumSize(320, 240);
    setCursor(Qt::CrossCursor);
    setAttribute(Qt::WA_OpaquePaintEvent, true);
    setMouseTracking(true); // hover coordinates without a button pressed
}

QSize FractalWidget::deviceSize() const
{
    const qreal dpr = devicePixelRatio();
    return {qRound(width() * dpr), qRound(height() * dpr)};
}

void FractalWidget::setImage(const QImage &image)
{
    m_image = image;
    // A full-size frame maps 1:1 onto device pixels; a preview is smaller
    // and gets stretched in paintEvent either way.
    m_image.setDevicePixelRatio(devicePixelRatio());
    update();
}

void FractalWidget::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.fillRect(rect(), Qt::black);
    if (m_image.isNull()) return;

    if (m_image.size() == deviceSize()) {
        painter.drawImage(0, 0, m_image); // sharp, one image pixel per device pixel
    } else {
        // Half-resolution preview, or a stale frame right after a resize:
        // stretch it over the widget until the sharp frame arrives.
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        painter.drawImage(rect(), m_image);
    }
}

void FractalWidget::resizeEvent(QResizeEvent *e)
{
    QWidget::resizeEvent(e);
    emit canvasResized(deviceSize());
}

bool FractalWidget::event(QEvent *e)
{
    // Moving the window to a screen with another scale factor changes the
    // device size without a resize.
    if (e->type() == QEvent::DevicePixelRatioChange) emit canvasResized(deviceSize());
    return QWidget::event(e);
}

void FractalWidget::wheelEvent(QWheelEvent *e)
{
    const double steps = e->angleDelta().y() / 120.0;
    // Wheel up -> zoom in: a factor < 1 shrinks the visible span.
    emit zoomRequested(toDevice(e->position()), std::pow(1.2, -steps));
}

void FractalWidget::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton) {
        m_dragging = true;
        m_lastMouse = e->position();
    } else if (e->button() == Qt::RightButton) {
        emit juliaSeedPicked(toDevice(e->position()));
    }
}

void FractalWidget::mouseMoveEvent(QMouseEvent *e)
{
    if (m_dragging) {
        emit panRequested(toDevice(e->position() - m_lastMouse));
        m_lastMouse = e->position();
    }
    emit hovered(toDevice(e->position()));
}

void FractalWidget::mouseReleaseEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton) m_dragging = false;
}

} // namespace fr
