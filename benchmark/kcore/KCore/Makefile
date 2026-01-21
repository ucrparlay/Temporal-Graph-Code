ifdef GCC
CC = g++
else
CC = clang++
endif

CPPFLAGS = -std=c++20 -Wall -Wextra -Werror

INCLUDE_PATH = -I../../../third_party/parlaylib/include/ -I../../../

ifdef CILKPLUS
CC = clang++
CPPFLAGS += -DPARLAY_CILKPLUS -DCILK -fcilkplus
else ifdef OPENCILK
CPPFLAGS += -DPARLAY_OPENCILK -DCILK -fopencilk
else ifdef SERIAL
CPPFLAGS += -DPARLAY_SEQUENTIAL
else
CPPFLAGS += -pthread
endif

ifdef DEBUG
CPPFLAGS += -DDEBUG -Og
else ifdef PERF
CC = g++
CPPFLAGS += -Og -mcx16 -march=native -g
else ifdef MEMCHECK
CPPFLAGS += -Og -mcx16 -DPARLAY_SEQUENTIAL
else
CPPFLAGS += -O3 -mcx16 -march=native
endif

ifdef STDALLOC
CPPFLAGS += -DPARLAY_USE_STD_ALLOC
endif

all: kcore kcore_otf kcore_base

kcore:	kcore.cpp kcore.h
	$(CC) $(CPPFLAGS) $(INCLUDE_PATH) kcore.cpp -o kcore

kcore_base:	kcore_base.cpp kcore_base.h
	$(CC) $(CPPFLAGS) $(INCLUDE_PATH) kcore_base.cpp -o kcore_base

kcore_otf:	kcore_otf.cpp kcore_otf.h
	$(CC) $(CPPFLAGS) $(INCLUDE_PATH) kcore_otf.cpp -o kcore_otf

clean:
	rm kcore kcore_otf kcore_base
