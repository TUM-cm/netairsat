all: checkmakefiles
	cd src && $(MAKE)

clean: checkmakefiles
	cd src && $(MAKE) clean

cleanall: checkmakefiles
	cd src && $(MAKE) MODE=release clean
	cd src && $(MAKE) MODE=debug clean
	rm -f src/Makefile

# generates src/Makefile (not in the repository, it holds the local INET path):
#   make makefiles INET_PROJ=/path/to/inet-4.7.0
makefiles:
	@if [ -z "$(INET_PROJ)" ]; then \
	echo 'usage: make makefiles INET_PROJ=/path/to/inet-4.7.0'; \
	exit 1; \
	fi
	cd src && opp_makemake -f --deep -KINET_PROJ=$(INET_PROJ) -DINET_IMPORT \
		-I'$$(INET_PROJ)/src' -L'$$(INET_PROJ)/src' -l'INET$$(D)'

checkmakefiles:
	@if [ ! -f src/Makefile ]; then \
	echo; \
	echo '======================================================================='; \
	echo 'src/Makefile does not exist. Generate it with your INET location:'; \
	echo '  make makefiles INET_PROJ=/path/to/inet-4.7.0'; \
	echo '(the OMNeT++ IDE generates it itself when it builds the project)'; \
	echo '======================================================================='; \
	echo; \
	exit 1; \
	fi
