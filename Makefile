# Builds ZXZCharge.exe with MinGW-w64 (MSYS2 MINGW64/UCRT64 shell, or any mingw g++ on PATH).
CXX      ?= g++
WINDRES  ?= windres
CXXFLAGS ?= -std=c++17 -finput-charset=UTF-8 -Os -Wall -Wno-missing-field-initializers -ffunction-sections -fdata-sections \
            -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00
LDFLAGS  ?= -municode -mwindows -static -s -Wl,--gc-sections
LIBS     := -lwinhttp -lversion -lcomdlg32 -lhid -lsetupapi -lcfgmgr32 -lole32 -lcomctl32 -lgdi32 -lruntimeobject -lws2_32 -ldwmapi -loleacc -loleaut32 -lole32 -luuid -lgdiplus -lshlwapi

SRC := $(wildcard src/*.cpp) $(wildcard src/drivers/*.cpp)
OBJ := $(patsubst src/%.cpp,build/%.o,$(SRC)) build/app_res.o

ZXZCharge.exe: $(OBJ)
	$(CXX) $(LDFLAGS) $^ -o $@ $(LIBS)

build/%.o: src/%.cpp $(wildcard src/*.h src/drivers/*.h)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -municode -c $< -o $@

build/app_res.o: res/app.rc res/app.manifest res/app.ico
	@mkdir -p build
	$(WINDRES) -i $< -o $@ --include-dir res

clean:
	rm -rf build ZXZCharge.exe

test: build/app_res.o
	@mkdir -p build
	$(CXX) -std=c++17 -O2 -Wall tests/rapoo_protocol_test.cpp -o build/rapoo_protocol_test.exe
	./build/rapoo_protocol_test.exe
	$(CXX) $(CXXFLAGS) tests/rapoo_driver_test.cpp src/drivers/rapoo.cpp -o build/rapoo_driver_test.exe
	./build/rapoo_driver_test.exe

	$(CXX) $(CXXFLAGS) -DUNICODE -static tests/features_test.cpp src/music.cpp -o build/features_test.exe $(LIBS)
	./build/features_test.exe
	$(CXX) $(CXXFLAGS) -DUNICODE -static tests/panel_test.cpp build/app_res.o -o build/panel_test.exe $(LIBS)
	./build/panel_test.exe
	$(CXX) $(CXXFLAGS) -DUNICODE -static tests/widget_layout_test.cpp src/tray_mirror.cpp -o build/widget_layout_test.exe -lcomctl32 -lgdi32 -ldwmapi -loleacc -loleaut32 -lole32 -luuid -lgdiplus -lshlwapi
	./build/widget_layout_test.exe
	$(CXX) $(CXXFLAGS) -DUNICODE -static tests/multimon_test.cpp src/tray_mirror.cpp build/app_res.o -o build/multimon_test.exe -lcomctl32 -lgdi32 -ldwmapi -loleacc -loleaut32 -lole32 -luuid -lgdiplus -lshlwapi
	./build/multimon_test.exe
	$(CXX) $(CXXFLAGS) -DUNICODE -static tests/fullscreen_test.cpp src/tray_mirror.cpp build/app_res.o -o build/fullscreen_test.exe -lcomctl32 -lgdi32 -ldwmapi -loleacc -loleaut32 -lole32 -luuid -lgdiplus -lshlwapi
	./build/fullscreen_test.exe
	$(CXX) $(CXXFLAGS) -DUNICODE -static tests/charging_animation_test.cpp src/tray_mirror.cpp build/app_res.o -o build/charging_animation_test.exe -lcomctl32 -lgdi32 -ldwmapi -loleacc -loleaut32 -lole32 -luuid -lgdiplus -lshlwapi
	./build/charging_animation_test.exe
	$(CXX) -std=c++17 -O2 -static tests/music_bridge_test.cpp -o build/music_bridge_test.exe -lws2_32
	python tests/music_bridge_test.py build/music_bridge_test.exe
	node tests/music_extension_test.cjs

.PHONY: clean test
