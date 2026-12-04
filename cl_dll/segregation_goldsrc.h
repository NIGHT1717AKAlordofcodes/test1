// C++ / Half-Life client DLL / GoldSrc Half-Life SDK (repository version)
#ifndef SEGREGATION_GOLDSRC_H
#define SEGREGATION_GOLDSRC_H

#include <stdlib.h>
#include "cvardef.h"

namespace SegregationGoldsrc
{
    static int priorities[65] = {};
    static cvar_t *crosshair_enabled = 0;

    static bool parse_integer(const char *text, long minimum, long maximum, int *value)
    {
        if (!text || !*text) return false;
        char *end = 0;
        const long parsed = strtol(text, &end, 10);
        if (*end || parsed < minimum || parsed > maximum) return false;
        *value = static_cast<int>(parsed);
        return true;
    }

    static void set_priority()
    {
        int index = 0, priority = 0;
        if (gEngfuncs.Cmd_Argc() != 3 ||
            !parse_integer(gEngfuncs.Cmd_Argv(1), 1, 64, &index) ||
            !parse_integer(gEngfuncs.Cmd_Argv(2), -127, 127, &priority))
        {
            gEngfuncs.Con_Printf("Usage: segregation_set_priority <1-64> <-127..127>\n");
            return;
        }
        priorities[index] = priority;
        gEngfuncs.Con_Printf("Segregation: player %d priority %d\n", index, priority);
    }

    static void get_priorities()
    {
        int max_clients = gEngfuncs.GetMaxClients();
        if (max_clients > 64) max_clients = 64;
        for (int index = 1; index <= max_clients; ++index)
        {
            hud_player_info_t info = {};
            gEngfuncs.pfnGetPlayerInfo(index, &info);
            if (info.name && info.name[0])
                gEngfuncs.Con_Printf("%d: %s priority %d\n", index, info.name, priorities[index]);
        }
    }

    static void init()
    {
        // Client slots are reused across sessions, so do not retain priorities.
        for (int index = 0; index <= 64; ++index) priorities[index] = 0;
        static bool registered = false;
        if (!registered)
        {
            gEngfuncs.pfnAddCommand("segregation_set_priority", set_priority);
            gEngfuncs.pfnAddCommand("segregation_get_priorities", get_priorities);
            crosshair_enabled = gEngfuncs.pfnRegisterVariable("segregation_crosshair", "0", 0);
            registered = true;
        }
    }

    static void redraw(int intermission)
    {
        if (intermission || !crosshair_enabled || crosshair_enabled->value == 0) return;
        SCREENINFO screen = {};
        screen.iSize = sizeof(screen);
        if (!gEngfuncs.pfnGetScreenInfo(&screen) || screen.iWidth < 20 || screen.iHeight < 20) return;
        const int x = screen.iWidth / 2;
        const int y = screen.iHeight / 2;
        gEngfuncs.pfnFillRGBA(x - 7, y, 15, 1, 255, 255, 255, 255);
        gEngfuncs.pfnFillRGBA(x, y - 7, 1, 15, 255, 255, 255, 255);
    }
}
#endif
