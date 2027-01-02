QT -= gui
QT += core network
CONFIG += dll plugin c++11
win32:TARGET = ../../parser5chan
else:TARGET = ../parser5chan
TEMPLATE = lib
DEFINES += _LIB_VERSION="\\\"1.2.2\\\""
SOURCES += parser5chan.cpp
HEADERS += parser5chan.h
