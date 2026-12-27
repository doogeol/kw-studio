# The models of the DMA tests that belong to no real controller.
# 실제 컨트롤러에 속하지 않는 DMA 테스트 모델
kw_add_host_test(model_dmadev VARIANTS c01 COMPONENTS arch soc
  SOURCES test_dma_models.c dmadev_model.c ram_model.c simdma_model.c ${KW_TEST_STUB_KERNEL})
