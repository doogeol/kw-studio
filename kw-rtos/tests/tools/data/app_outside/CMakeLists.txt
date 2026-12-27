# An application outside the tree of kw-rtos: this is the whole file. Configure it with -DKW_BOARD=<board>.
# kw-rtos 트리 밖의 앱이다. 이 파일이 전부다. -DKW_BOARD=<board>로 구성한다.
cmake_minimum_required(VERSION 3.21)
find_package(KwRtos REQUIRED HINTS $ENV{KW_ROOT})
project(hello LANGUAGES C ASM)
kw_add_image(hello COMPONENTS ${KW_FIRMWARE_COMPONENTS} SOURCES main.c)
