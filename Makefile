CXXFLAGS := -std=c++20 -fvisibility=hidden -fPIC -O2 -Wall -Ivendor
LDLIBS := -Wl,--exclude-libs,ALL -Wl,-z,defs -pthread -lcairo -lX11 -ldl
.PHONY: all test install
all: Ashkit.clap

ash.a ash.h &: engine.blood main.blood package.blood package.lock
	blood build ashkit --opt 1 --emit staticlib --emit-header ash.h -o ash.a

studio.inc: studio.png
	xxd -i studio.png > studio.inc.tmp
	mv studio.inc.tmp studio.inc

Ashkit.clap: host.cpp kit.hpp studio.inc ash.a ash.h Makefile
	$(CXX) $(CXXFLAGS) -shared host.cpp ash.a $(LDLIBS) -o $@

host_test: tests.cpp host.cpp kit.hpp studio.inc ash.a ash.h Makefile
	$(CXX) $(CXXFLAGS) tests.cpp ash.a $(LDLIBS) -lgtest -lgtest_main -o $@

test: all host_test
	blood check
	blood test
	blood lint
	./host_test

install: all
	install -Dm755 Ashkit.clap $(HOME)/.clap/Ashkit.clap
	install -Dm755 Ashkit.clap $(HOME)/.lv2/Ashkit.lv2/Ashkit.so
	install -Dm644 manifest.ttl $(HOME)/.lv2/Ashkit.lv2/manifest.ttl
