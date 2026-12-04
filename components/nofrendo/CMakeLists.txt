# nofrendo NES emulator (GPL-2.0, Matthew Conte / Neil Stevens), from espressif/esp32-nesemu 693e378.
# The OS layer (osd_*) lives in main/game.c.
file(GLOB SRCS *.c cpu/*.c libsnss/*.c nes/*.c sndhrdw/*.c mappers/*.c)
idf_component_register(SRCS ${SRCS}
                       INCLUDE_DIRS . cpu libsnss nes sndhrdw)
# old C: bool/true/false are an enum here, which clashes with C23 keywords
target_compile_options(${COMPONENT_LIB} PRIVATE -std=gnu11 -w -Wno-error -O2)
