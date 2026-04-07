QT += core gui widgets network sql multimedia
CONFIG += c++17

TARGET = lembrei-desktop
TEMPLATE = app

SOURCES += \
    src/main.cpp \
    src/mainwindow.cpp \
    src/taskrepository.cpp \
    src/syncservice.cpp \
    src/notificationservice.cpp

HEADERS += \
    src/task.h \
    src/mainwindow.h \
    src/taskrepository.h \
    src/syncservice.h \
    src/notificationservice.h
