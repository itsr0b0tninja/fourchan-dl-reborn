QT -= gui
QT += core network
CONFIG += dll plugin c++11
win32:TARGET = ../../parser5chan
else:TARGET = ../parser5chan
TEMPLATE = lib
DEFINES += _LIB_VERSION="\\\"1.2.6\\\""
SOURCES += parser5chan.cpp live5chan_gateway.cpp
HEADERS += parser5chan.h live5chan_gateway.h cidpolicy.h
RESOURCES += boardslive.qrc
