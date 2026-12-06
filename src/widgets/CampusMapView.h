#ifndef LOCKERHUB_CAMPUSMAPVIEW_H
#define LOCKERHUB_CAMPUSMAPVIEW_H

#include <QGraphicsView>

class CabinetSelection;
class LockerService;

class CampusMapView : public QGraphicsView
{
    Q_OBJECT

public:
    explicit CampusMapView(CabinetSelection *selection, LockerService *service, QWidget *parent = nullptr);

    void zoomBy(qreal factor);
    void resetView();

signals:
    void enterRequested();

protected:
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    void fitMap();

    CabinetSelection *selection;
    qreal zoom = 1.0;
};

#endif
