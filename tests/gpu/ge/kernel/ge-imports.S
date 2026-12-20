.set noreorder

#include "pspimport.s"

# 6.60/6.61 NIDs, from ge.prx's export table. Only these firmwares export them: sceGe_driver doesn't
# export the sceGe_user NIDs.
IMPORT_START "sceGe_driver",0x00010000
IMPORT_FUNC	"sceGe_driver",0x5D28A52B,sceGeEdramGetSize
IMPORT_FUNC	"sceGe_driver",0x547EC5F0,sceGeEdramGetHwSize
IMPORT_FUNC	"sceGe_driver",0xD8633888,sceGeEdramSetSize
IMPORT_FUNC	"sceGe_driver",0xAFE6C9EF,sceGeListEnQueue
IMPORT_FUNC	"sceGe_driver",0x4B9554EB,sceGeListSync
IMPORT_FUNC	"sceGe_driver",0x71F8DB0E,sceGeBreak
