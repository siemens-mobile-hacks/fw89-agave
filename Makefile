# SPDX-License-Identifier: MIT
FW89 ?= ../FW89
SDK ?= $(or $(FW89_SDK),$(FW89)/build/sgold2-240x320-debug/sdk)
VERSION := $(shell python3 -c 'import json; print(json.load(open("fw89.json"))["version"])')
PKG = python3 $(FW89)/tools/sdk/fw89pkg.py
Z = $(FW89)/third_party/zlib
B = build
OUT = agave.pkg89
OBJ = $(addprefix $(B)/,app.o reader.o meter.o downloads.o history.o page.o library.o arena.o compact.o sites.o fetch.o net.o url.o html.o adler32.o crc32.o inflate.o inffast.o inftrees.o zutil.o)
FLAGS = -DFW89_APP_VERSION='"$(VERSION)"' -I$(B)/ON -I$(B)/src/include -I$(Z) -DZ_SOLO -MMD -MP -Wall
.PHONY: $(OUT) modules
$(OUT):
	$(PKG) build . --sdk $(SDK)

modules: $(B)/small.elf
$(B)/small.elf: $(B)/agave.elf tools/compact.py
	python3 tools/compact.py $< $@
$(B)/app.o: fw89.json
$(B)/agave.elf: $(OBJ) $(B)/renderer.o
	$(PKG) elf --thumb --sdk $(SDK) -o $@ $^
$(B)/%.o: src/%.c $(B)/renderer.o
	$(PKG) cc --sdk $(SDK) $(FLAGS) -c $< -o $@
$(B)/%.o: $(Z)/%.c $(B)/renderer.o
	$(PKG) cc --sdk $(SDK) $(FLAGS) -c $< -o $@
$(B)/renderer.o: tools/hooks.py tools/link.sh tools/engine.ld src/support.c src/jump.S src/port.cpp src/image.h src/phone_font.h $(B)/compiled
	python3 tools/hooks.py $(B)
	cp src/phone_font.h $(B)/picasso/src/phone_font.h
	ninja -C $(B)/ps -j8
	cp src/image.h $(B)/src/src/webcore/platform/picasso/PhoneImage.h
	cp src/port.cpp $(B)/src/src/webcore/platform/network/curl/ResourceHandleManagerCurl.cpp
	ninja -C $(B)/ON -j12
	bash tools/link.sh $(B)
$(B)/prepared: vendor/agave.tar.gz tools/prepare.sh tools/port.sh tools/runtime.cpp.in tools/assert.h.in
	mkdir -p $(B) tmp
	if test -L $(B)/nx; then mv $(B) "tmp/old-$$(date +%s%N)" && mkdir $(B); fi
	cd $(B) && export here=$(CURDIR)/tools root=$(abspath $(FW89)) && \
	ln -s $(abspath $(SDK))/include nx && bash ../tools/prepare.sh && bash ../tools/port.sh
	touch $@
$(B)/compiled: $(B)/prepared tools/compile.sh
	cd $(B) && bash ../tools/compile.sh
	touch $@
-include $(OBJ:.o=.d)

$(B)/pan.o: src/page.c $(B)/renderer.o
	$(PKG) cc --sdk $(SDK) $(FLAGS) -DFIRST_LINK='"http://fw89.test/"' -c $< -o $@
$(B)/reference.o: FLAGS += -DAGAVE_FULL_PAINT
$(B)/reference.o $(B)/fixture.o: src/page.c $(B)/renderer.o
	$(PKG) cc --sdk $(SDK) $(FLAGS) -DAGAVE_VERIFY_SAVES -DFIRST_LINK='"http://10.0.2.2:8891/"' -c $< -o $@
$(B)/timed.o: src/app.c $(B)/renderer.o
	$(PKG) cc --sdk $(SDK) $(FLAGS) -DAGAVE_TIMING -c $< -o $@
-include $(B)/timed.d
$(B)/pan.pkg89 $(B)/fixture.pkg89 $(B)/reference.pkg89: $(B)/%.pkg89: $(filter-out $(B)/app.o $(B)/page.o,$(OBJ)) $(B)/timed.o $(B)/%.o $(B)/renderer.o
	$(PKG) elf --thumb --sdk $(SDK) -o $(B)/$*.elf $^
	python3 tools/compact.py $(B)/$*.elf $(B)/$*-small.elf
	$(PKG) pkg -o $@ --name agave --version $(VERSION) --title "Agave Browser" $(B)/$*-small.elf
-include $(B)/pan.d $(B)/fixture.d $(B)/reference.d

.PHONY: check
check: $(OUT)
	$(CC) -std=gnu17 -Wall -O2 -Isrc -idirafter $(SDK)/include src/history.c test/history.c -Wl,--wrap=malloc -o $(B)/history-test
	$(B)/history-test
	$(CC) -std=gnu17 -Wall -O2 -Isrc -idirafter $(SDK)/include src/arena.c test/arena.c -o $(B)/arena-test
	$(B)/arena-test
	python3 test/elf.py $(FW89) $(B)
	$(CC) -std=gnu17 -Wall -Wextra -Isrc src/url.c src/html.c test/reader.c -o $(B)/reader-test
	$(B)/reader-test
	$(CC) -std=gnu17 -Wall -Isrc -idirafter $(SDK)/include src/reader.c test/paging.c -o $(B)/paging-test
	$(B)/paging-test
	$(CC) -std=gnu17 -Wall -Isrc -idirafter $(SDK)/include src/url.c src/sites.c test/sites.c -o $(B)/sites-test
	$(B)/sites-test
	$(CC) -std=gnu17 -Wall -ffunction-sections -Wl,--gc-sections -Isrc -idirafter $(SDK)/include src/net.c src/compact.c test/compact.c -lz -o $(B)/compact-test
	$(B)/compact-test
	$(CC) -std=gnu17 -Wall -Isrc -idirafter $(SDK)/include src/net.c src/compact.c src/url.c test/retry.c -lz -o $(B)/retry-test
	$(B)/retry-test
	$(CC) -std=gnu17 -Wall -ffunction-sections -Wl,--gc-sections -Isrc -idirafter $(SDK)/include -DDOWNLOADS='"downloads"' src/library.c src/url.c test/transfer.c -lpthread -o $(B)/transfer-test
	cd $(B) && ./transfer-test

$(B)/live.o: src/app.c test/live.h $(B)/renderer.o
	$(PKG) cc --sdk $(SDK) $(FLAGS) -DAGAVE_LIVE_TEST -c $< -o $@
$(B)/live.pkg89: $(filter-out $(B)/app.o,$(OBJ)) $(B)/live.o $(B)/renderer.o
	$(PKG) elf --thumb --sdk $(SDK) -o $(B)/live.elf $^
	python3 tools/compact.py $(B)/live.elf $(B)/live-small.elf
	$(PKG) pkg -o $@ --name agave --version $(VERSION) --title "Agave Browser" $(B)/live-small.elf
-include $(B)/live.d

$(B)/popular.h: test/popular.txt
	python3 -c 'import json,sys; print(",\n".join(map(json.dumps,sys.stdin.read().splitlines())))' < $< > $@
$(B)/popular.o: src/app.c $(B)/popular.h $(B)/renderer.o
	$(PKG) cc --sdk $(SDK) $(FLAGS) -I$(B) -DAGAVE_POPULAR -c $< -o $@
$(B)/popular.pkg89: $(filter-out $(B)/app.o,$(OBJ)) $(B)/popular.o $(B)/renderer.o
	$(PKG) elf --thumb --sdk $(SDK) -o $(B)/popular.elf $^
	python3 tools/compact.py $(B)/popular.elf $(B)/popular-small.elf
	$(PKG) pkg -o $@ --name agave --version $(VERSION) --title "Agave Browser" $(B)/popular-small.elf
-include $(B)/popular.d

# Saved-response tests use the normal decoder, with the page's network calls replaced.
$(B)/offline-page.o: src/page.c $(B)/renderer.o
	$(PKG) cc --sdk $(SDK) $(FLAGS) -DAGAVE_OFFLINE -Ddownload=replay_download -c $< -o $@
$(B)/offline.o: test/offline.c $(B)/popular.h $(B)/renderer.o
	$(PKG) cc --sdk $(SDK) $(FLAGS) -Isrc -I$(B) -Ddownload=replay_download -c $< -o $@
$(B)/offline.pkg89: $(filter-out $(B)/app.o $(B)/page.o,$(OBJ)) $(B)/popular.o $(B)/offline-page.o $(B)/offline.o $(B)/renderer.o
	$(PKG) elf --thumb --sdk $(SDK) -o $(B)/offline.elf $^
	python3 tools/compact.py $(B)/offline.elf $(B)/offline-small.elf
	$(PKG) pkg -o $@ --name agave --version $(VERSION) --title "Agave Browser" $(B)/offline-small.elf
-include $(B)/offline-page.d $(B)/offline.d
