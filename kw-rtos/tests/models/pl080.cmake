# The model of the PL080 and the PL081, alone.
# PL080과 PL081 모델만 따로 검사한다.
kw_add_host_test(model_pl080 VARIANTS c01 SOURCES test_pl080_model.c pl080_model.c ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc)
