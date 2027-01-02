QT += core network
QT -= gui
TEMPLATE = app
CONFIG += console c++11
CONFIG -= app_bundle
TARGET = live-5chan-network-smoke
DESTDIR = ../portable
DEFINES += _LIB_VERSION="\\\"1.2.6\\\""
INCLUDEPATH += ../gui ../plugins/parser5chan
SOURCES += live-5chan-network-smoke.cpp \
           ../plugins/parser5chan/parser5chan.cpp \
           ../plugins/parser5chan/live5chan_gateway.cpp
HEADERS += ../plugins/parser5chan/parser5chan.h \
           ../plugins/parser5chan/live5chan_gateway.h \
           ../plugins/parser5chan/cidpolicy.h
RESOURCES += ../plugins/parser5chan/boardslive.qrc
