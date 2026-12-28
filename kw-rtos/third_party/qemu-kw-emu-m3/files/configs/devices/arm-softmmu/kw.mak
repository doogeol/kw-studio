# SPDX-License-Identifier: GPL-2.0-or-later
#
# The machines that the tests of kw-rtos use, and no other:
#   configure --without-default-devices --with-devices-arm=kw
# kw-rtos 테스트가 쓰는 머신만 빌드한다. 위의 configure 옵션과 함께 쓴다.
CONFIG_KW_EMU_M3=y
CONFIG_MPS2=y
CONFIG_NETDUINO2=y
# -device loader / -device loader 옵션
CONFIG_GENERIC_LOADER=y
# target/arm refers to it whatever the machines are
# 어떤 머신을 고르든 target/arm이 참조한다
CONFIG_ARM_GICV5=y
