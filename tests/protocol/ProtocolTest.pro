QT = core testlib
TEMPLATE = app
TARGET = protocol-check
CONFIG += c++17 testcase console
CONFIG -= app_bundle

SOURCES += ProtocolTest.cpp
include(../../common/protocol.pri)
