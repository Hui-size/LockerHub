#include "CabinetSelection.h"

#include <QDebug>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

CabinetSelection::CabinetSelection(QObject *parent)
    : QObject(parent)
{
    QFile file(QStringLiteral(":/lockerhub/campus.json"));
    if (!file.open(QIODevice::ReadOnly)) {
        qWarning() << "Could not open campus configuration:" << file.errorString();
        return;
    }

    const auto document = QJsonDocument::fromJson(file.readAll());
    const auto cabinets = document.object().value(QStringLiteral("cabinets")).toArray();
    QSet<QString> ids;
    for (const auto &value : cabinets) {
        const auto item = value.toObject();
        CampusCabinet cabinet{
            item.value(QStringLiteral("id")).toString(),
            item.value(QStringLiteral("location")).toString(),
            QPointF(item.value(QStringLiteral("x")).toDouble(-1),
                    item.value(QStringLiteral("y")).toDouble(-1)),
            item.value(QStringLiteral("lockerCount")).toInt()
        };
        if (cabinet.id.isEmpty() || cabinet.location.isEmpty() || cabinet.lockerCount <= 0 ||
            cabinet.mapPosition.x() < 0 || cabinet.mapPosition.y() < 0 ||
            ids.contains(cabinet.id)) {
            qWarning() << "Invalid campus cabinet:" << cabinet.id;
            continue;
        }
        ids.insert(cabinet.id);
        entries.append(cabinet);
    }

    if (!entries.isEmpty()) {
        selectedIndex = 0;
    }
}

const CampusCabinet *CabinetSelection::current() const
{
    return selectedIndex >= 0 ? &entries.at(selectedIndex) : nullptr;
}

void CabinetSelection::select(int index)
{
    if (index >= 0 && index < entries.size() && index != selectedIndex) {
        selectedIndex = index;
        emit changed(index);
    }
}
