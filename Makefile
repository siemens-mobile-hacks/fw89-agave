# SPDX-License-Identifier: MIT
FW89 ?= ../FW89
SDK ?= $(FW89)/build/sgold2-240x320-debug/sdk
PKG = python3 $(FW89)/tools/sdk/fw89pkg.py
Z = $(FW89)/third_party/zlib
ifeq ($(JS),0)
B = build-static
MODE = OFF
OUT = agave-static.pkg89
STATIC_PATCH = && bash ../tools/static.sh
STATIC_DEP = tools/static.sh
FLAGS = -DAGAVE_STATIC
else
B = build
MODE = ON
OUT = agave.pkg89
endif
OBJ = $(addprefix $(B)/,app.o page.o arena.o sites.o fetch.o net.o url.o html.o adler32.o crc32.o inflate.o inffast.o inftrees.o zutil.o)
FLAGS +=  -I$(B)/$(MODE) -I$(B)/src/include -I$(Z) -DZ_SOLO -MMD -MP -Wall
$(OUT): $(B)/agave.elf tools/compact.py
	python3 tools/compact.py $< $(B)/small.elf
	$(PKG) pkg -o $@ --name agave --version 1.2 --title Agave $(B)/small.elf
$(B)/agave.elf: $(OBJ) $(B)/renderer.o
	$(PKG) elf --thumb --sdk $(SDK) -o $@ $^
$(B)/%.o: src/%.c $(B)/renderer.o
	$(PKG) cc --sdk $(SDK) $(FLAGS) -c $< -o $@
$(B)/%.o: $(Z)/%.c $(B)/renderer.o
	$(PKG) cc --sdk $(SDK) $(FLAGS) -c $< -o $@
$(B)/renderer.o: tools/hooks.py tools/link.sh tools/engine.ld src/support.c src/regex.c src/jump.S src/port.cpp src/image.h $(B)/compiled
	python3 tools/hooks.py $(B)
	cp src/image.h $(B)/src/src/webcore/platform/picasso/PhoneImage.h
	cp src/port.cpp $(B)/src/src/webcore/platform/network/curl/ResourceHandleManagerCurl.cpp
	ninja -C $(B)/$(MODE) -j12
	bash tools/link.sh $(B) $(MODE)
$(B)/prepared: tools/prepare.sh tools/port.sh $(STATIC_DEP) tools/runtime.cpp.in tools/assert.h.in
	mkdir -p $(B) tmp
	if test -L $(B)/nx; then mv $(B) "tmp/old-$$(date +%s%N)" && mkdir $(B); fi
	cd $(B) && export here=$(CURDIR)/tools root=$(abspath $(FW89)) && \
	ln -s $(abspath $(SDK))/include nx && bash ../tools/prepare.sh && bash ../tools/port.sh $(STATIC_PATCH)
	touch $@
$(B)/compiled: $(B)/prepared tools/compile.sh
	cd $(B) && bash ../tools/compile.sh $(MODE)
	touch $@
-include $(OBJ:.o=.d)

$(B)/fixture.o: src/page.c $(B)/renderer.o
	$(PKG) cc --sdk $(SDK) $(FLAGS) -DFIRST_LINK='"http://10.0.2.2:8891/"' -c $< -o $@
$(B)/fixture.pkg89: $(filter-out $(B)/page.o,$(OBJ)) $(B)/fixture.o $(B)/renderer.o
	$(PKG) elf --thumb --sdk $(SDK) -o $(B)/fixture.elf $^
	python3 tools/compact.py $(B)/fixture.elf $(B)/test.elf
	$(PKG) pkg -o $@ --name agave --version 1.2 --title Agave $(B)/test.elf
-include $(B)/fixture.d

.PHONY: check
check: $(OUT)
	python3 test/elf.py $(FW89) $(B)
	$(CC) -std=gnu17 -Wall -Wextra -Isrc src/url.c src/html.c test/reader.c -o $(B)/reader-test
	$(B)/reader-test
	$(CC) -std=gnu17 -Wall -Isrc -idirafter $(SDK)/include src/url.c src/sites.c test/sites.c -o $(B)/sites-test
	$(B)/sites-test

$(B)/live.o: src/app.c test/live.h $(B)/renderer.o
	$(PKG) cc --sdk $(SDK) $(FLAGS) -DAGAVE_LIVE_TEST -c $< -o $@
$(B)/live.pkg89: $(filter-out $(B)/app.o,$(OBJ)) $(B)/live.o $(B)/renderer.o
	$(PKG) elf --thumb --sdk $(SDK) -o $(B)/live.elf $^
	python3 tools/compact.py $(B)/live.elf $(B)/live-small.elf
	$(PKG) pkg -o $@ --name agave --version 1.2 --title Agave $(B)/live-small.elf
-include $(B)/live.d
