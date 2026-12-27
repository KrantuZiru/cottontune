# Called by build.ps1. Needs w64devkit's bin folder on PATH.
CXXFLAGS := -std=c++20 -O3 -march=x86-64-v2 -Wall -Wextra -Isrc -Itests -isystem third_party/onnxruntime -DUNICODE -D_UNICODE -DNOMINMAX -MMD -MP
LDLIBS   := -lole32 -loleaut32 -luuid -lavrt -lksuser -lpropsys -lgdi32 -luser32 -ldwmapi -luxtheme -lcomdlg32 -lshell32 -lwinmm -lpsapi -lversion -lmsimg32 -lbcrypt -lwinhttp

LIB_SRC  := $(filter-out src/app/main.cpp,$(wildcard src/*/*.cpp))
APP_SRC  := $(wildcard src/app/main.cpp)
TEST_SRC := $(wildcard tests/*.cpp)
APP_RC   := $(wildcard src/app/app.rc)

ART      := build/src/app/art.res

LIB_OBJ  := $(LIB_SRC:%.cpp=build/%.o)
APP_OBJ  := $(APP_SRC:%.cpp=build/%.o) $(APP_RC:%.rc=build/%.res)
TEST_OBJ := $(TEST_SRC:%.cpp=build/%.o)

all: build/tests.exe $(if $(APP_SRC),build/cottontune.exe)

build/tests.exe: $(TEST_OBJ) $(LIB_OBJ) $(ART)
	g++ -static -o $@ $^ $(LDLIBS)

build/cottontune.exe: $(APP_OBJ) $(LIB_OBJ) $(ART)
	g++ -static -mwindows -s -o $@ $^ $(LDLIBS)

build/%.o: %.cpp Makefile
	@mkdir -p $(dir $@)
	g++ $(CXXFLAGS) -c -o $@ $<

build/%.res: %.rc $(wildcard src/app/*.ico) $(wildcard src/app/*.manifest) $(wildcard art/*.bmp)
	@mkdir -p $(dir $@)
	windres -O coff -o $@ $<

-include $(LIB_OBJ:.o=.d) $(filter %.d,$(APP_OBJ:.o=.d)) $(TEST_OBJ:.o=.d)
