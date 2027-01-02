QT -= gui
QT += core network
CONFIG += console c++11
CONFIG -= app_bundle
TARGET = parser5chan-smoke
DESTDIR = ../portable
TEMPLATE = app
INCLUDEPATH += ../plugins/parser5chan ../gui
DEFINES += _LIB_VERSION="\\\"1.2.6\\\""
SOURCES += parser5chan-smoke.cpp ../plugins/parser5chan/parser5chan.cpp \
           ../plugins/parser5chan/live5chan_gateway.cpp
HEADERS += ../plugins/parser5chan/parser5chan.h \
           ../plugins/parser5chan/live5chan_gateway.h \
           ../plugins/parser5chan/cidpolicy.h
RESOURCES += ../plugins/parser5chan/boardslive.qrc
