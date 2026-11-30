# Host-side unit tests for the pure components — no ESP-IDF required.
#   make        # build + run all suites
#   make clean

CC      ?= cc
CFLAGS  ?= -std=c11 -Wall -Wextra -O2
LDLIBS  ?= -lm

CORE_INC  := -I../../components/thermostat_core/include
OCC_INC   := -I../../components/occupancy/include
SHT_INC   := -I../../components/sht4x/include
I18N_INC  := -I../../components/i18n/include
FB_INC    := -I../../components/fieldbus_map/include
BAC_INC   := -I../../components/bacnet/include
UI_INC    := -I../../components/ui_oled/include $(I18N_INC)
I18N_SRC  := ../../components/i18n/i18n.c
BAC       := ../../components/bacnet

.PHONY: all test clean preview
all: test

test: test_thermostat_core test_occupancy test_sht4x test_i18n test_ui \
      test_fieldbus_map test_bacnet_crc test_bacnet_frame test_bacnet_tag test_bacnet_apdu test_bacnet_mstp_fsm
	@echo "=== thermostat_core ==="; ./test_thermostat_core
	@echo "=== occupancy ===";       ./test_occupancy
	@echo "=== sht4x ===";           ./test_sht4x
	@echo "=== i18n ===";            ./test_i18n
	@echo "=== ui ===";              ./test_ui
	@echo "=== fieldbus_map ===";    ./test_fieldbus_map
	@echo "=== bacnet_crc ===";      ./test_bacnet_crc
	@echo "=== bacnet_frame ===";    ./test_bacnet_frame
	@echo "=== bacnet_tag ===";      ./test_bacnet_tag
	@echo "=== bacnet_apdu ===";     ./test_bacnet_apdu
	@echo "=== bacnet_mstp_fsm ==="; ./test_bacnet_mstp_fsm

preview: preview_ui
	./preview_ui

preview_ui: preview_ui.c ../../components/ui_oled/ui_oled.c ../../components/ui_oled/font5x7.inc $(I18N_SRC)
	$(CC) -DUI_OLED_HOST $(CFLAGS) $(UI_INC) preview_ui.c $(I18N_SRC) -o preview_ui $(LDLIBS)

test_thermostat_core: test_thermostat_core.c ../../components/thermostat_core/thermostat_core.c
	$(CC) $(CFLAGS) $(CORE_INC) $^ -o $@ $(LDLIBS)

test_occupancy: test_occupancy.c ../../components/occupancy/occupancy_logic.c
	$(CC) $(CFLAGS) $(OCC_INC) $^ -o $@ $(LDLIBS)

test_sht4x: test_sht4x.c ../../components/sht4x/sht4x_logic.c
	$(CC) $(CFLAGS) $(SHT_INC) $^ -o $@ $(LDLIBS)

test_i18n: test_i18n.c $(I18N_SRC)
	$(CC) $(CFLAGS) $(I18N_INC) $^ -o $@ $(LDLIBS)

test_ui: test_ui.c ../../components/ui_oled/ui_oled.c ../../components/ui_oled/font5x7.inc $(I18N_SRC)
	$(CC) -DUI_OLED_HOST $(CFLAGS) $(UI_INC) test_ui.c $(I18N_SRC) -o $@ $(LDLIBS)

test_fieldbus_map: test_fieldbus_map.c ../../components/fieldbus_map/fieldbus_map.c
	$(CC) $(CFLAGS) $(FB_INC) $^ -o $@ $(LDLIBS)

test_bacnet_crc: test_bacnet_crc.c $(BAC)/bacnet_crc.c
	$(CC) $(CFLAGS) $(BAC_INC) $^ -o $@ $(LDLIBS)

test_bacnet_frame: test_bacnet_frame.c $(BAC)/bacnet_mstp_frame.c $(BAC)/bacnet_crc.c
	$(CC) $(CFLAGS) $(BAC_INC) $^ -o $@ $(LDLIBS)

test_bacnet_tag: test_bacnet_tag.c $(BAC)/bacnet_tag.c
	$(CC) $(CFLAGS) $(BAC_INC) $^ -o $@ $(LDLIBS)

test_bacnet_apdu: test_bacnet_apdu.c $(BAC)/bacnet_apdu.c $(BAC)/bacnet_tag.c
	$(CC) $(CFLAGS) $(BAC_INC) $^ -o $@ $(LDLIBS)

test_bacnet_mstp_fsm: test_bacnet_mstp_fsm.c $(BAC)/bacnet_mstp_fsm.c
	$(CC) $(CFLAGS) $(BAC_INC) $^ -o $@ $(LDLIBS)

render_screens: render_screens.c ../../components/ui_oled/ui_oled.c ../../components/ui_oled/font5x7.inc $(I18N_SRC)
	$(CC) -DUI_OLED_HOST $(CFLAGS) $(UI_INC) render_screens.c $(I18N_SRC) -o render_screens $(LDLIBS)

clean:
	rm -f test_thermostat_core test_occupancy test_sht4x test_i18n test_ui \
	      test_fieldbus_map test_bacnet_crc test_bacnet_frame test_bacnet_tag test_bacnet_apdu test_bacnet_mstp_fsm \
	      render_screens preview_ui
