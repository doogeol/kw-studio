# The model of an eMMC device, alone: no controller, no driver.
kw_add_host_test(model_emmc VARIANTS c01 SOURCES test_emmc_card_model.c emmc_card_model.c ${KW_TEST_STUB_KERNEL}
  COMPONENTS arch soc)
