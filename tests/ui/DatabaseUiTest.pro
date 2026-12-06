ROOT = $$clean_path($$PWD/../..)
include($$ROOT/LockerHub.pro)
TARGET = database-ui-check
CONFIG += testcase console
QT += testlib
SOURCES -= src/main.cpp
for(item, SOURCES): APP_SOURCES += $$absolute_path($$item, $$ROOT)
for(item, HEADERS): APP_HEADERS += $$absolute_path($$item, $$ROOT)
for(item, FORMS): APP_FORMS += $$absolute_path($$item, $$ROOT)
for(item, RESOURCES): APP_RESOURCES += $$absolute_path($$item, $$ROOT)
SOURCES = $$APP_SOURCES $$PWD/DatabaseUiTest.cpp
HEADERS = $$APP_HEADERS
FORMS = $$APP_FORMS
RESOURCES = $$APP_RESOURCES
