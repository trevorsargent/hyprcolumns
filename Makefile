CXXFLAGS ?= -O2 -g
CXXFLAGS += -shared -fPIC --no-gnu-unique -Wall -Wextra -std=c++23 -DWLR_USE_UNSTABLE
INCLUDES  = $(shell pkg-config --cflags pixman-1 libdrm hyprland)
SRC       = $(wildcard src/*.cpp)
TARGET    = hyprcolumns.so

$(TARGET): $(SRC) $(wildcard src/*.hpp)
	$(CXX) $(CXXFLAGS) $(INCLUDES) $(SRC) -o $@

# swap the running compositor over to a fresh build; the layout is saved and
# restored across the unload
reload: $(TARGET)
	hyprctl plugin unload $(abspath $(TARGET))
	hyprctl plugin load $(abspath $(TARGET))

clean:
	rm -f $(TARGET)

.PHONY: clean reload
