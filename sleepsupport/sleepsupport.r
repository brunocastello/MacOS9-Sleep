#include "MacTypes.r"

data 'INIT' (0, "Sleep Support", sysHeap, locked) { $$read("Loader.flt") };
data 'SlpP' (128) { $$read("support.pef") };

resource 'vers' (1) {
	0x01, 0x00, development, 0x01, verUS,
	"1.0d1", "1.0d1, sleep for Macs without official Mac OS 9 support"
};
