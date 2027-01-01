# SPDX-License-Identifier: MIT
idf_component_register(SRCS "display.cpp" "krfont.c" "cyrfont.c" "aafont.c"
                       INCLUDE_DIRS "include"
                       REQUIRES lovyan_gfx esp_driver_ledc esp_driver_gpio driver
                       EMBED_FILES "fonts/kr16.bin" "fonts/kr10.bin" "fonts/cjk16.bin")
