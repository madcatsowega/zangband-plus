/* Stub when Zborg is not linked (RetroFW port). */
#include "angband.h"

void do_cmd_borg(void)
{
	bell("The Borg is not available in this build.");
}
