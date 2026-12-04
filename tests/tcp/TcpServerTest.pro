QT = core network testlib
TEMPLATE = app
TARGET = tcp-check
CONFIG += c++17 testcase console
CONFIG -= app_bundle

INCLUDEPATH += ../../src/network

SOURCES += TcpServerTest.cpp ../../src/network/TcpServer.cpp
HEADERS += ../../src/network/TcpServer.h
include(../../common/protocol.pri)
