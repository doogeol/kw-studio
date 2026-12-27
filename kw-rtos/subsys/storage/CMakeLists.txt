# Partitions of the devicetree, behind the classes flash, block and mmc (kw/storage.h).
# flash, block, mmc 클래스를 이용하는 devicetree 파티션이다(kw/storage.h).
kw_component(storage SOURCES kw_storage.c ENABLE KW_CFG_STORAGE)
