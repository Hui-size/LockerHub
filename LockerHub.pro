QT += core gui widgets network sql
CONFIG += c++17
TEMPLATE = app
TARGET = LockerHub

SOURCES += \
    src/main.cpp \
    src/ui/MainWindow.cpp \
    src/ui/PlaceholderPage.cpp

HEADERS += \
    src/ui/MainWindow.h \
    src/ui/PlaceholderPage.h

FORMS += src/ui/MainWindow.ui
RESOURCES += resources/lockerhub.qrc
