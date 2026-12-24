# No component: the sources of the eMMC subsystem stand in the line of class mmc in dts/bindings/classes.json. An image
# compiles them when its devicetree has an eMMC host, so a board that adds or drops the eMMC edits no image. The option
# KW_CFG_EMMC=1 is the consent of the board.
