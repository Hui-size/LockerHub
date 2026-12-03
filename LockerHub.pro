QT += core gui widgets network sql
CONFIG += c++17
TEMPLATE = app
TARGET = LockerHub

SOURCES += \
    src/main.cpp \
    src/ui/MainWindow.cpp

HEADERS += src/ui/MainWindow.h
FORMS += src/ui/MainWindow.ui
DISTFILES += resources/lockerhub.qrc
