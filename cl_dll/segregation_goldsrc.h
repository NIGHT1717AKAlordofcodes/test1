// C++ / Half-Life client DLL / GoldSrc Half-Life SDK (repository version)
#ifndef SEGREGATION_GOLDSRC_H
#define SEGREGATION_GOLDSRC_H

#include <stdlib.h>
#include <math.h>
#include "usercmd.h"
#include "in_buttons.h"
#include "const.h"
#include "pm_defs.h"
#include "pmtrace.h"
#include "event_api.h"
#include "cvardef.h"
#include "cl_entity.h"
#include "triangleapi.h"

namespace SegregationGoldsrc
{
    static int priorities[65] = {};
    static cvar_t *crosshair_enabled = 0;
    static cvar_t *esp_enabled = 0;
    static cvar_t *bhop_enabled = 0;
    static cvar_t *autostrafe_enabled = 0;
    static cvar_t *aim_enabled = 0;
    static cvar_t *aim_fov = 0;
    static cvar_t *autoshoot_enabled = 0;
    struct WeaponSnapshot
    {
        bool valid;
        int id, clip, reloading, special_reload, viewmodel;
        float time, next_attack, next_primary_attack;
    };
    static WeaponSnapshot weapon = {};
    static void record_weapon(const local_state_t *from, const local_state_t *state, bool predicted)
    {
        weapon = WeaponSnapshot();
        if (!from || !state || !predicted) return;
        const int id = state->client.m_iId;
        // Only standard HL1 clip-based hitscan weapons are eligible.
        if (id != 2 && id != 3 && id != 4 && id != 7) return;
        const weapon_data_t &data = state->weapondata[id];
        if (from->client.m_iId != id || from->weapondata[id].m_iId != id) return;
        weapon.id = id;
        weapon.clip = data.m_iClip;
        weapon.reloading = data.m_fInReload;
        weapon.special_reload = data.m_fInSpecialReload;
        weapon.viewmodel = state->client.viewmodel;
        weapon.next_attack = state->client.m_flNextAttack;
        weapon.next_primary_attack = data.m_flNextPrimaryAttack;
        weapon.time = gEngfuncs.GetClientTime();
        weapon.valid = true;
    }
    static bool weapon_ready(float now)
    {
        return weapon.valid && isfinite(now) && isfinite(weapon.time) && now >= weapon.time &&
            now - weapon.time < 0.25f && weapon.viewmodel && weapon.clip > 0 &&
            !weapon.reloading && !weapon.special_reload &&
            isfinite(weapon.next_attack) && isfinite(weapon.next_primary_attack) &&
            weapon.next_attack <= 0 && weapon.next_primary_attack <= 0;
    }

    struct MovementSnapshot
    {
        bool valid;
        int onground, movetype, waterlevel, dead, spectator;
        float time;
    };
    static MovementSnapshot movement = {};
    static float previous_yaw = 0;
    static bool has_previous_yaw = false;
    static void reset_movement() { movement = MovementSnapshot(); weapon = WeaponSnapshot(); has_previous_yaw = false; }
    static void record_movement(const playermove_t *pmove, int server)
    {
        if (!pmove || server) return;
        movement.onground = pmove->onground;
        movement.movetype = pmove->movetype;
        movement.waterlevel = pmove->waterlevel;
        movement.dead = pmove->dead;
        movement.spectator = pmove->spectator;
        movement.time = gEngfuncs.GetClientTime();
        movement.valid = true;
    }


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
        reset_movement();
        // Client slots are reused across sessions, so do not retain priorities.
        for (int index = 0; index <= 64; ++index) priorities[index] = 0;
        static bool registered = false;
        if (!registered)
        {
            gEngfuncs.pfnAddCommand("segregation_set_priority", set_priority);
            gEngfuncs.pfnAddCommand("segregation_get_priorities", get_priorities);
            crosshair_enabled = gEngfuncs.pfnRegisterVariable("segregation_crosshair", "0", 0);
            esp_enabled = gEngfuncs.pfnRegisterVariable("segregation_esp", "0", 0);
            bhop_enabled = gEngfuncs.pfnRegisterVariable("segregation_bhop", "0", 0);
            autostrafe_enabled = gEngfuncs.pfnRegisterVariable("segregation_autostrafe", "0", 0);
            aim_enabled = gEngfuncs.pfnRegisterVariable("segregation_aim", "0", 0);
            aim_fov = gEngfuncs.pfnRegisterVariable("segregation_aim_fov", "15", 0);
            autoshoot_enabled = gEngfuncs.pfnRegisterVariable("segregation_autoshoot", "0", 0);
            registered = true;
        }
    }

    static float angle_delta(float angle)
    {
        if (!isfinite(angle)) return 0;
        angle = fmodf(angle + 180.0f, 360.0f);
        if (angle < 0) angle += 360.0f;
        return angle - 180.0f;
    }

    static bool select_target(const usercmd_t *cmd, float *angles)
    {
        cl_entity_t *local = gEngfuncs.GetLocalPlayer();
        event_api_t *events = gEngfuncs.pEventAPI;
        if (!local || g_iUser1 || !events || !events->EV_LocalPlayerViewheight ||
            !events->EV_SetUpPlayerPrediction || !events->EV_PushPMStates ||
            !events->EV_PopPMStates || !events->EV_SetSolidPlayers ||
            !events->EV_SetTraceHull || !events->EV_PlayerTrace || !events->EV_IndexFromTrace)
            return false;
        float fov = aim_fov ? aim_fov->value : 15.0f;
        if (!(fov > 0.0f && fov <= 180.0f)) return false;
        float view_height[3] = {};
        events->EV_LocalPlayerViewheight(view_height);
        float eyes[3] = {local->origin[0] + view_height[0], local->origin[1] + view_height[1], local->origin[2] + view_height[2]};
        int best_priority = -128;
        float best_fov = fov;
        bool found = false;
        int max_clients = gEngfuncs.GetMaxClients();
        if (max_clients > 64) max_clients = 64;
        events->EV_SetUpPlayerPrediction(false, true);
        events->EV_PushPMStates();
        events->EV_SetSolidPlayers(local->index - 1);
        events->EV_SetTraceHull(2);
        for (int index = 1; index <= max_clients; ++index)
        {
            cl_entity_t *player = gEngfuncs.GetEntityByIndex(index);
            if (!player || !player->player || !player->model || index == local->index ||
                priorities[index] == -1 || player->curstate.spectator ||
                player->curstate.messagenum < local->curstate.messagenum ||
                player->curstate.movetype == 0 || player->curstate.movetype == 6) continue;
            hud_player_info_t info = {};
            gEngfuncs.pfnGetPlayerInfo(index, &info);
            if (!info.name || !info.name[0]) continue;
            // Aim at the received origin, not an unverified bone or hitbox index.
            float point[3] = {player->origin[0], player->origin[1], player->origin[2]};
            const float dx = point[0] - eyes[0], dy = point[1] - eyes[1], dz = point[2] - eyes[2];
            const float horizontal = sqrtf(dx * dx + dy * dy);
            if (!isfinite(horizontal) || !isfinite(dz) || horizontal < 0.001f) continue;
            const float pitch = -atan2f(dz, horizontal) * 57.2957795f;
            const float yaw = atan2f(dy, dx) * 57.2957795f;
            const float delta_pitch = angle_delta(pitch - cmd->viewangles[0]);
            const float delta_yaw = angle_delta(yaw - cmd->viewangles[1]);
            const float distance = sqrtf(delta_pitch * delta_pitch + delta_yaw * delta_yaw);
            if (!(distance <= fov) || priorities[index] < best_priority ||
                (priorities[index] == best_priority && distance >= best_fov)) continue;
            pmtrace_t trace = {};
            events->EV_PlayerTrace(eyes, point, PM_NORMAL, -1, &trace);
            if (events->EV_IndexFromTrace(&trace) != index) continue;
            best_priority = priorities[index];
            best_fov = distance;
            angles[0] = pitch; angles[1] = yaw; angles[2] = 0;
            found = true;
        }
        events->EV_PopPMStates();
        return found;
    }

    static void create_move(usercmd_t *cmd, int active, int alive)
    {
        if (!cmd || !active || !alive || g_iUser1 || gHUD.m_iIntermission) { has_previous_yaw = false; return; }
        const float now = gEngfuncs.GetClientTime();
        const bool current = movement.valid && now >= movement.time && now - movement.time < 0.25f &&
            movement.movetype == MOVETYPE_WALK && movement.waterlevel < 2 && !movement.dead && !movement.spectator;
        const float yaw_change = has_previous_yaw ? angle_delta(cmd->viewangles[1] - previous_yaw) : 0;
        previous_yaw = cmd->viewangles[1];
        has_previous_yaw = true;
        const bool jumping = (cmd->buttons & IN_JUMP) != 0;
        if (current && jumping && movement.onground == -1)
        {
            if (bhop_enabled && bhop_enabled->value != 0) cmd->buttons &= ~IN_JUMP;
            if (autostrafe_enabled && autostrafe_enabled->value != 0 && fabsf(yaw_change) > 0.01f)
            {
                float speed = gEngfuncs.GetClientMaxspeed();
                if (!(speed > 0.0f && speed <= 1000.0f)) speed = 320.0f;
                cmd->sidemove = yaw_change > 0 ? -speed : speed;
            }
        }
        if (!current || !aim_enabled || aim_enabled->value == 0) return;
        const bool manual_attack = (cmd->buttons & IN_ATTACK) != 0;
        const bool auto_attack = autoshoot_enabled && autoshoot_enabled->value != 0 &&
            !(cmd->buttons & (IN_RELOAD | IN_ATTACK2)) && !cmd->weaponselect && weapon_ready(now);
        if (!manual_attack && !auto_attack) return;
        float target[3];
        if (!select_target(cmd, target)) return;
        if (auto_attack) cmd->buttons |= IN_ATTACK;
        const float radians = angle_delta(target[1] - cmd->viewangles[1]) * 0.01745329252f;
        const float forward = cmd->forwardmove, side = cmd->sidemove;
        // Preserve world-space movement when the outgoing command changes yaw.
        cmd->forwardmove = cosf(radians) * forward - sinf(radians) * side;
        cmd->sidemove = sinf(radians) * forward + cosf(radians) * side;
        cmd->viewangles[0] = target[0];
        cmd->viewangles[1] = target[1];
        cmd->viewangles[2] = 0;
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
