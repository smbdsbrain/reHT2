set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR arm)
set(CMAKE_C_COMPILER arm-linux-gnueabihf-gcc)
set(CMAKE_CXX_COMPILER arm-linux-gnueabihf-g++)

# Cross builds do not execute target code during configuration.
if(NOT CMAKE_CROSSCOMPILING_EMULATOR)
    find_program(REHT2_QEMU_ARM NAMES qemu-arm qemu-arm-static)
    if(REHT2_QEMU_ARM)
        set(CMAKE_CROSSCOMPILING_EMULATOR "${REHT2_QEMU_ARM};-L;/usr/arm-linux-gnueabihf")
    endif()
endif()
