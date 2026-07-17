QT       += core gui sql network

greaterThan(QT_MAJOR_VERSION, 4): QT += widgets

# Windows：链接 user32.lib（AllowSetForegroundWindow 等 Win32 API；MSVC 不会自动链接）
win32: LIBS += -luser32

CONFIG += c++11

# You can make your code fail to compile if it uses deprecated APIs.
# In order to do so, uncomment the following line.
#DEFINES += QT_DISABLE_DEPRECATED_BEFORE=0x060000    # disables all the APIs deprecated before Qt 6.0.0

SOURCES += \
    main.cpp \
    atomisland.cpp \
    nativesource.cpp

HEADERS += \
    atomisland.h \
    statusdata.h \
    nativesource.h

# Default rules for deployment.
qnx: target.path = /tmp/$${TARGET}/bin
else: unix:!android: target.path = /opt/$${TARGET}/bin
!isEmpty(target.path): INSTALLS += target
