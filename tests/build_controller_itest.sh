#!/bin/bash
# Builds controller_itest inside the builder container from the fork's real helper sources.
set -e
SRC=${SRC:-/w/Desktop-App/src}
V=/w/vcpkg/installed-ws-x64-linux/ws-x64-linux
g++ -std=c++17 -O1 -g -Wall -Wno-deprecated-declarations -Wno-cpp -Wno-unused-function \
  -DSPDLOG_COMPILED_LIB -DSPDLOG_FMT_EXTERNAL -DWS_LINUX_RUN_DIR='"/var/run/windscribe"' -DWS_LINUX_INSTALL_DIR='"/opt/windscribe"' \
  -DWS_PRODUCT_NAME='"Windscribe"' -DWS_PRODUCT_NAME_LOWER='"windscribe"' \
  -I$SRC/helper/linux -I$SRC/helper/common -I$SRC/client/client-common -I$V/include \
  ${ITEST_DIR:-/w/itest}/controller_itest.cpp \
  $SRC/helper/linux/ikev2/ikev2_config.cpp $SRC/helper/linux/ikev2/ikev2_controller.cpp \
  $SRC/helper/linux/ikev2/vici_client.cpp $SRC/helper/linux/ikev2/vici_message.cpp \
  $SRC/helper/linux/utils.cpp $SRC/helper/linux/close_tcp_connections.cpp $SRC/helper/common/io_posix.cpp $SRC/helper/common/spawn_posix.cpp \
  $SRC/helper/common/validation_posix.cpp $SRC/client/client-common/types/ipaddress.cpp \
  -L$V/lib -lspdlog -lfmt -lskyr-url -lpthread -o ${OUT:-/w/testbin}/controller_itest
echo BUILT
