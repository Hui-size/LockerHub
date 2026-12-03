#ifndef LOCKERHUB_CAMPUSMAPVIEW_H
#define LOCKERHUB_CAMPUSMAPVIEW_H

#include <QGraphicsView>

class CabinetSelection;

class CampusMapView : public QGraphicsView
{
    Q_OBJECT

public:
    explicit CampusMapView(CabinetSelection *selection, QWidget *parent = nullptr);

    void zoomBy(qreal factor);
    void resetView();

protected:
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    void fitMap();

    qreal zoom = 1.0;
};

#endif
