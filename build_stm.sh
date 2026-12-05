#!/bin/sh

cmake -S stm32_node -B build-stm -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=$PWD/stm32_node/cmake/gcc-arm-none-eabi.cmake \
  -DCMAKE_BUILD_TYPE=Debug
cmake --build build-stm
# STM32_Programmer_CLI not installed in this environment, commenting out flash step
# STM32_Programmer_CLI -c port=SWD mode=UR -w build-stm/stm32_node.elf -v -rst
