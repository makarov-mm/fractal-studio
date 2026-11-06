// Shows the rendered image and turns mouse gestures into view requests.
//
// Everything the widget reports is in device pixels (the widget's logical
// size times its device pixel ratio), so the render fills a high-DPI screen
// pixel for pixel. Preview frames rendered at a reduced resolution are
// stretched over the widget until the full-quality frame replaces them.
#pragma once

#include <QImage>
#include <QPointF>
#include <QSize>
#include <QWidget>

namespace fr {

class FractalWidget : public QWidget {
    Q_OBJECT
public:
    explicit FractalWidget(QWidget *parent = nullptr);

    // Size of the render target that fills the widget sharply.
    [[nodiscard]] QSize deviceSize() const;

    void setImage(const QImage &image);

signals:
    void zoomRequested(QPointF devicePos, double factor);
    void panRequested(QPointF deviceDelta);
    void canvasResized(QSize deviceSize);
    void hovered(QPointF devicePos);         // for the coordinate read-out
    void juliaSeedPicked(QPointF devicePos); // right-click: pick a Julia c

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    bool event(QEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;

private:
    QImage m_image;
    QPointF m_lastMouse;
    bool m_dragging = false;

    [[nodiscard]] QPointF toDevice(QPointF logical) const { return logical * devicePixelRatio(); }
};

} // namespace fr
