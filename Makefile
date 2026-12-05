MODE ?= debug

.PHONY: all clean cleanall makefiles checkmakefiles inet

all: src/Makefile
	$(MAKE) -C third_party/queueinglib MODE=$(MODE)
	$(MAKE) -C src MODE=$(MODE)

inet:
	$(MAKE) -C third_party/inet MODE=$(MODE)

src/Makefile:
	$(MAKE) makefiles

clean: checkmakefiles
	$(MAKE) -C src MODE=$(MODE) clean

cleanall: checkmakefiles
	$(MAKE) -C src MODE=release clean
	$(MAKE) -C src MODE=debug clean
	$(MAKE) -C third_party/queueinglib MODE=release clean
	$(MAKE) -C third_party/queueinglib MODE=debug clean
	rm -f src/Makefile

makefiles:
	cd src && opp_makemake -f --deep \
		-KQUEUEINGLIB_PROJ=../third_party/queueinglib \
		-KINET_PROJ=../third_party/inet \
		-DQUEUEING_IMPORT \
		'-I$$(QUEUEINGLIB_PROJ)' \
		'-L$$(QUEUEINGLIB_PROJ)' \
		'-lqueueinglib$$(D)' \
		'-I$$(INET_PROJ)/src' \
		'-L$$(INET_PROJ)/src' \
		'-lINET$$(D)' \
		'-I.'

checkmakefiles:
	@if [ ! -f src/Makefile ]; then \
	echo; \
	echo '======================================================================='; \
	echo 'src/Makefile does not exist. Please use "make makefiles" to generate it!'; \
	echo '======================================================================='; \
	echo; \
	exit 1; \
	fi
