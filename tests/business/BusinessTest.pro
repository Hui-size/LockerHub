QT = core gui sql testlib
TEMPLATE = app
TARGET = business-check
CONFIG += c++17 testcase console
CONFIG -= app_bundle

SOURCES += BusinessTest.cpp \
    ../../src/database/DatabaseManager.cpp \
    ../../src/database/LockerRepository.cpp \
    ../../src/models/LockerDomain.cpp \
    ../../src/services/LockerService.cpp

HEADERS += ../../src/services/LockerService.h
RESOURCES += ../../resources/lockerhub.qrc
