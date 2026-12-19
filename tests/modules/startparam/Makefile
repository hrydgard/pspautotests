all:
	$(MAKE) --no-print-directory -f child.mak
	$(MAKE) --no-print-directory -f startparam.mak

clean:
	$(MAKE) --no-print-directory -f child.mak clean
	$(MAKE) --no-print-directory -f startparam.mak clean

rebuild: clean all
