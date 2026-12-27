# The model of an eMMC device, alone: no controller, no driver.
# 컨트롤러나 드라이버 없이 eMMC 장치 모델만 검사한다.
kw_add_host_test(model_emmc VARIANTS c01 SOURCES test_emmc_card_model.c emmc_card_model.c ${KW_TEST_STUB_KERNEL}
  COMPONENTS arch soc)
