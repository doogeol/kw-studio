# Export lines of compiler helpers, no code. kw_libgcc64.c and kw_libgcc64s.c belong to no component: kw_add_image() adds
# them to an image that names the group libgcc64 or libgcc64s in EXPORTS.
# 컴파일러 보조 함수의 내보내기 행만 있고 코드는 없다. kw_libgcc64.c와 kw_libgcc64s.c는 컴포넌트에 속하지 않는다. EXPORTS에
# libgcc64나 libgcc64s 그룹을 지정한 이미지에 kw_add_image()가 추가한다.
kw_component(libgcc SOURCES kw_libgcc.c TARGET_ONLY ENABLE KW_CFG_MODULES)
