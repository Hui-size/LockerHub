QT += core gui widgets network sql
CONFIG += c++17
TEMPLATE = app
TARGET = LockerHub

SOURCES += \
    src/main.cpp \
    src/database/DatabaseManager.cpp \
    src/database/LockerRepository.cpp \
    src/models/LockerDomain.cpp \
    src/models/LockerTableModel.cpp \
    src/models/TrafficLogModel.cpp \
    src/services/LockerService.cpp \
    src/services/DeviceSync.cpp \
    src/services/CommandTracker.cpp \
    src/services/DoorMonitor.cpp \
    src/services/AlarmService.cpp \
    src/services/OperationReviewService.cpp \
    src/services/ParcelService.cpp \
    src/network/TcpServer.cpp \
    src/ui/MainWindow.cpp \
    src/ui/PlaceholderPage.cpp \
    src/ui/ParcelPage.cpp \
    src/ui/ParcelReviewDialog.cpp \
    src/ui/OperationReviewDialog.cpp \
    src/ui/OperationsPage.cpp \
    src/ui/StatisticsPanel.cpp \
    src/ui/CsvExport.cpp \
    src/ui/AlarmPage.cpp \
    src/ui/TrafficLogPanel.cpp \
    src/ui/CabinetPage.cpp \
    src/ui/CabinetSelection.cpp \
    src/ui/CampusPage.cpp \
    src/ui/DoorPreviewDialog.cpp \
    src/widgets/CabinetView.cpp \
    src/widgets/CampusMapView.cpp \
    src/widgets/DoorItem.cpp

HEADERS += \
    src/database/DatabaseManager.h \
    src/database/LockerRepository.h \
    src/models/LockerDomain.h \
    src/models/LockerTableModel.h \
    src/models/TrafficLogModel.h \
    src/services/LockerService.h \
    src/services/DeviceSync.h \
    src/services/CommandTracker.h \
    src/services/DoorMonitor.h \
    src/services/AlarmService.h \
    src/services/OperationReviewService.h \
    src/services/ParcelService.h \
    src/network/TcpServer.h \
    src/ui/MainWindow.h \
    src/ui/PlaceholderPage.h \
    src/ui/ParcelPage.h \
    src/ui/ParcelReviewDialog.h \
    src/ui/OperationReviewDialog.h \
    src/ui/OperationsPage.h \
    src/ui/StatisticsPanel.h \
    src/ui/CsvExport.h \
    src/ui/AlarmPage.h \
    src/ui/TrafficLogPanel.h \
    src/ui/CabinetPage.h \
    src/ui/CabinetSelection.h \
    src/ui/CampusPage.h \
    src/ui/DoorPreviewDialog.h \
    src/widgets/CabinetView.h \
    src/widgets/CampusMapView.h \
    src/widgets/DoorItem.h

FORMS += src/ui/MainWindow.ui
RESOURCES += resources/lockerhub.qrc

include(common/protocol.pri)
