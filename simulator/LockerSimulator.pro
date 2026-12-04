QT = core gui widgets network
CONFIG += c++17
TEMPLATE = app
TARGET = LockerSimulator

SOURCES += main.cpp SimulatorWindow.cpp CabinetSession.cpp SnapshotStore.cpp
HEADERS += SimulatorWindow.h CabinetSession.h SnapshotStore.h
RESOURCES += simulator.qrc
include(../common/protocol.pri)
