#include "CabinetSelection.h"
#include "../services/LockerService.h"

CabinetSelection::CabinetSelection(LockerService *service, QObject *parent)
    : QObject(parent), service(service), selectedIndex(service->cabinets().isEmpty() ? -1 : 0)
{
}

const QList<Cabinet> &CabinetSelection::cabinets() const
{
    return service->cabinets();
}

const Cabinet *CabinetSelection::current() const
{
    return service->cabinetAt(selectedIndex);
}

void CabinetSelection::select(int index)
{
    if (index != selectedIndex && service->cabinetAt(index)) {
        selectedIndex = index;
        emit changed(index);
    }
}
