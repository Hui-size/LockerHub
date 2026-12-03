QT += core gui widgets network sql
CONFIG += c++17
TEMPLATE = app
TARGET = LockerHub

SOURCES += \
    src/main.cpp \
    src/ui/MainWindow.cpp \
    src/ui/PlaceholderPage.cpp \
    src/ui/CabinetPage.cpp \
    src/ui/DoorPreviewDialog.cpp \
    src/widgets/CabinetView.cpp \
    src/widgets/DoorItem.cpp

HEADERS += \
    src/ui/MainWindow.h \
    src/ui/PlaceholderPage.h \
    src/ui/CabinetPage.h \
    src/ui/DoorPreviewDialog.h \
    src/widgets/CabinetView.h \
    src/widgets/DoorItem.h

FORMS += src/ui/MainWindow.ui
RESOURCES += resources/lockerhub.qrc
