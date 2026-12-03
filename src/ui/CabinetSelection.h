#ifndef LOCKERHUB_CABINETSELECTION_H
#define LOCKERHUB_CABINETSELECTION_H

#include <QList>
#include <QObject>
#include <QPointF>
#include <QString>

struct CampusCabinet
{
    QString id;
    QString location;
    QPointF mapPosition;
    int lockerCount;
};

class CabinetSelection : public QObject
{
    Q_OBJECT

public:
    explicit CabinetSelection(QObject *parent = nullptr);

    const QList<CampusCabinet> &cabinets() const { return entries; }
    int currentIndex() const { return selectedIndex; }
    const CampusCabinet *current() const;

public slots:
    void select(int index);

signals:
    void changed(int index);

private:
    QList<CampusCabinet> entries;
    int selectedIndex = -1;
};

#endif
