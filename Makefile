BOARD ?= esp32s3
CHIP ?= esp32
BUILD_MEMORY_TYPE ?= qio_opi
EXCLUDE_DIRS=${HOME}/Arduino/libraries/lvgl|${HOME}/Arduino/libraries/LovyanGFX|${HOME}/Arduino/libraries/esp32csim
BUILD_EXTRA_FLAGS += -DESP32
include ~/Arduino/libraries/makeEspArduino/makeEspArduino.mk
