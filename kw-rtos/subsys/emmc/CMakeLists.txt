# No component: the sources of the eMMC subsystem stand in the line of class mmc in dts/bindings/classes.json. An image
# compiles them when its devicetree has an eMMC host, so a board that adds or drops the eMMC edits no image. The option
# KW_CFG_EMMC=1 is the consent of the board.
# eMMC 하위 시스템은 별도 구성 요소가 없고 dts/bindings/classes.json의 mmc 클래스 행에 소스가 있다. 이미지의 devicetree에 eMMC
# 호스트가 있으면 컴파일하므로 보드에 eMMC를 추가하거나 빼도 이미지는 수정하지 않는다. 보드는 KW_CFG_EMMC=1로 사용을 허용한다.
