ifeq ($(strip $(DEVKITPRO)),)
$(error Set DEVKITPRO to the devkitPro installation directory)
endif

TOPDIR ?= $(CURDIR)
include $(DEVKITPRO)/libnx/switch_rules

TARGET := NXLoad
APP_TITLE := NXLoad
APP_AUTHOR := Small182
APP_VERSION := 1.0.5.6
NXLOAD_BUILD_SHA ?= $(shell git -C "$(TOPDIR)" rev-parse HEAD 2>/dev/null || printf '%s' "$${GITHUB_SHA:-unknown}")
NXLOAD_BUILD_RUN ?= $(if $(filter push,$(GITHUB_EVENT_NAME)),$(GITHUB_RUN_NUMBER))
ARCH := -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE
CFLAGS := -std=gnu11 -Wall -Wextra -O2 -ffunction-sections $(ARCH) $(INCLUDE) -D__SWITCH__ -DCURL_STATICLIB -DNXLOAD_VERSION=\"$(APP_VERSION)\" -DNXLOAD_BUILD_SHA=\"$(NXLOAD_BUILD_SHA)\" -DNXLOAD_BUILD_RUN=\"$(NXLOAD_BUILD_RUN)\"
LDFLAGS := -specs=$(LIBNX)/switch.specs $(ARCH)
PKG_CONFIG := $(PORTLIBS)/bin/aarch64-none-elf-pkg-config
PORT_PACKAGES := mpv sdl2 SDL2_ttf SDL2_image libxml-2.0 libarchive
NXLOAD_NETWORK := $(TOPDIR)/.nxdeps/install
ARCHIVE_LIB := $(NXLOAD_NETWORK)/lib/libarchive.a
PORT_LIBS := $(shell PKG_CONFIG_PATH="$(NXLOAD_NETWORK)/lib/pkgconfig" $(PKG_CONFIG) --static --libs $(PORT_PACKAGES))
TITLEDB := $(TOPDIR)/romfs/titledb.bin
CATALOG_META := $(TOPDIR)/romfs/catalog-meta.tsv
ROMSHQ_SEED := $(TOPDIR)/romfs/romshq.tsv.gz
GALLERIES := $(TOPDIR)/romfs/gallery/.ready
NETWORK_LIBS := $(addprefix $(NXLOAD_NETWORK)/lib/,libcurl.a libmbedtls.a libmbedx509.a libmbedcrypto.a)
LIBS := $(NETWORK_LIBS) $(subst -larchive,$(ARCHIVE_LIB),$(PORT_LIBS)) -lGLESv2 -lz -lnx -lm

ifeq ($(TOPDIR),$(CURDIR))
export TOPDIR
export OUTPUT := $(CURDIR)/$(TARGET)
export VPATH := $(CURDIR)/source:$(CURDIR)/source/platform:$(CURDIR)/source/app:$(CURDIR)/source/ui
export DEPSDIR := $(CURDIR)/build
export INCLUDE := -I$(TOPDIR)/source -I$(NXLOAD_NETWORK)/include -I$(PORTLIBS)/include -I$(LIBNX)/include -I$(PORTLIBS)/include/libxml2
export LIBPATHS := -L$(PORTLIBS)/lib -L$(LIBNX)/lib
export NROFLAGS := --icon=$(TOPDIR)/icon.jpg --nacp=$(OUTPUT).nacp --romfsdir=$(TOPDIR)/romfs
export LD := $(CC)

.PHONY: all clean
all: $(TITLEDB) $(CATALOG_META) $(GALLERIES)
	@mkdir -p build
	@$(MAKE) --no-print-directory -C build -f $(TOPDIR)/Makefile

$(TITLEDB) $(CATALOG_META) &: $(TOPDIR)/tools/build-metadata.py $(TOPDIR)/tools/title_db.py $(TOPDIR)/tools/catalog_metadata.py $(TOPDIR)/tools/nintendo-life.json.gz $(TOPDIR)/tools/nintendo-life-ratings.json
	python3 "$<" "$(TITLEDB)" --catalog-output "$(CATALOG_META)" --nintendo-life "$(TOPDIR)/tools/nintendo-life.json.gz" --nintendo-life-ratings "$(TOPDIR)/tools/nintendo-life-ratings.json"

$(GALLERIES): $(TOPDIR)/tools/build-galleries.py
	python3 $< $@

clean:
	rm -rf build $(TARGET).elf $(TARGET).nacp $(TARGET).nro
else
OFILES := main.o catalog.o game_info.o steam_media.o cover_cache.o fichier.o partial.o unpack.o port_ledger.o port_journal.o install.o install_plan.o updater.o settings.o novelty.o language.o range.o net_failure.o tls_platform.o trailers.o safe_file.o app.o draw.o hints.o log.o keyboard.o queue_file.o history.o favorites.o grid.o widgets.o header.o view.o transfer_state.o power.o thread.o wall_clock.o covers.o game_page.o game_files.o parts.o queue.o saved.o file_name.o units.o selection.o pipeline.o update_flow.o screen_library.o screen_settings.o screen_game.o screen_downloads.o dialog.o toast.o dialogs.o input_dialogs.o input_game.o input_downloads.o input_settings.o input_library.o layers.o jobs.o auto_retry.o frame.o navigation.o panel.o
all: $(OUTPUT).nro
$(OUTPUT).nro: $(OUTPUT).elf $(OUTPUT).nacp $(TITLEDB) $(CATALOG_META) $(GALLERIES) $(ROMSHQ_SEED)
$(OUTPUT).elf: $(OFILES) $(ARCHIVE_LIB)
-include $(addprefix $(DEPSDIR)/,$(OFILES:.o=.d))
endif
