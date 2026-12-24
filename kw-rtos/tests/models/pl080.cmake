# The model of the PL080 and the PL081, alone.
kw_add_host_test(model_pl080 VARIANTS c01 SOURCES test_pl080_model.c pl080_model.c ${KW_TEST_STUB_KERNEL} COMPONENTS arch soc)
