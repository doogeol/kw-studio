# Start from the information block of the boot contract, request to the next start (kw/boot.h). The reset code calls it, so
# every firmware image lists it, together with crc. KW_CFG_UPDATE: images written in the field (kw/update.h).
# KW_CFG_UPDATE_SHELL: the commands boot and update; needs the components shell, fmt and err.
# 부팅 규약의 정보 블록을 읽어 시작하고 다음 부팅에 쓸 요청을 남긴다(kw/boot.h). 리셋 코드에서 호출하므로 모든 펌웨어 이미지에
# crc와 함께 넣는다. KW_CFG_UPDATE는 현장에서 이미지 쓰기(kw/update.h)를, KW_CFG_UPDATE_SHELL은 boot와 update 명령을 지원한다.
# 명령에는 shell, fmt, err 구성 요소가 필요하다.
kw_component(boot ENABLE KW_CFG_BOOT SOURCES kw_boot.c SOURCES_IF KW_CFG_UPDATE kw_update.c KW_CFG_UPDATE_SHELL kw_update_shell.c)
