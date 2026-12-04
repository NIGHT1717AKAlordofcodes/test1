// C++ / Half-Life client DLL / GoldSrc Half-Life SDK (repository version)
#ifndef SEGREGATION_GOLDSRC_H
#define SEGREGATION_GOLDSRC_H

#include <stdlib.h>
#include "cvardef.h"
#include "cl_entity.h"
#include "triangleapi.h"

namespace SegregationGoldsrc
{
    static int priorities[65] = {};
    static cvar_t *crosshair_enabled = 0;
    static cvar_t *esp_enabled = 0;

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
            esp_enabled = gEngfuncs.pfnRegisterVariable("segregation_esp", "0", 0);
            registered = true;
        }
    }

    static bool project(float *world, const SCREENINFO &screen, int *x, int *y)
    {
        float projected[3] = {};
        if (!gEngfuncs.pTriAPI || !gEngfuncs.pTriAPI->WorldToScreen ||
            gEngfuncs.pTriAPI->WorldToScreen(world, projected) != 0 ||
            !(projected[0] >= -1.0f && projected[0] <= 1.0f &&
              projected[1] >= -1.0f && projected[1] <= 1.0f)) return false;
        *x = static_cast<int>((projected[0] + 1.0f) * 0.5f * screen.iWidth);
        *y = static_cast<int>((1.0f - projected[1]) * 0.5f * screen.iHeight);
        return true;
    }

    static void draw_esp(const SCREENINFO &screen)
    {
        cl_entity_t *local = gEngfuncs.GetLocalPlayer();
        if (!local || g_iUser1) return;
        int max_clients = gEngfuncs.GetMaxClients();
        if (max_clients > 64) max_clients = 64;
        for (int index = 1; index <= max_clients; ++index)
        {
            cl_entity_t *player = gEngfuncs.GetEntityByIndex(index);
            if (!player || !player->player || !player->model || index == local->index ||
                player->curstate.spectator || player->curstate.messagenum < local->curstate.messagenum ||
                player->curstate.movetype == 0 || player->curstate.movetype == 6) continue;
            hud_player_info_t info = {};
            gEngfuncs.pfnGetPlayerInfo(index, &info);
            if (!info.name || !info.name[0]) continue;
            // SDK player hull heights; a rectangle is an approximation, not model hitboxes.
            const float half_height = player->curstate.usehull == 1 ? 18.0f : 36.0f;
            float top[3] = {player->origin[0], player->origin[1], player->origin[2] + half_height};
            float bottom[3] = {player->origin[0], player->origin[1], player->origin[2] - half_height};
            int tx, ty, bx, by;
            if (!project(top, screen, &tx, &ty) || !project(bottom, screen, &bx, &by)) continue;
            const int height = by - ty;
            if (height < 4 || height > screen.iHeight) continue;
            const int width = height / 2;
            const int left = tx - width / 2;
            if (left < 0 || left + width >= screen.iWidth) continue;
            gEngfuncs.pfnFillRGBA(left, ty, width, 1, 255, 255, 255, 255);
            gEngfuncs.pfnFillRGBA(left, by, width, 1, 255, 255, 255, 255);
            gEngfuncs.pfnFillRGBA(left, ty, 1, height, 255, 255, 255, 255);
            gEngfuncs.pfnFillRGBA(left + width, ty, 1, height, 255, 255, 255, 255);
            gEngfuncs.pfnDrawConsoleString(left, ty, info.name);
        }
    }

    static void redraw(int intermission)
    {
        if (intermission) return;
        const bool show_crosshair = crosshair_enabled && crosshair_enabled->value != 0;
        const bool show_esp = esp_enabled && esp_enabled->value != 0;
        if (!show_crosshair && !show_esp) return;
        SCREENINFO screen = {};
        screen.iSize = sizeof(screen);
        if (!gEngfuncs.pfnGetScreenInfo(&screen) || screen.iWidth < 20 || screen.iHeight < 20) return;
        if (show_esp) draw_esp(screen);
        if (show_crosshair)
        {
            const int x = screen.iWidth / 2;
            const int y = screen.iHeight / 2;
            gEngfuncs.pfnFillRGBA(x - 7, y, 15, 1, 255, 255, 255, 255);
            gEngfuncs.pfnFillRGBA(x, y - 7, 1, 15, 255, 255, 255, 255);
        }
    }
}
#endif
