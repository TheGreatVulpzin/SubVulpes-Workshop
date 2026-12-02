/* Spawn Selector. A port of the "Spawnar na concessionaria" patch of the old server manager to the public API.
 *
 * The World mode puts a new body at the world spawn point (logic.c, menu 1: team 7, a random place in the spawn area).
 * The old patch wrote that point and stopped the level loader from writing it again. The API has no write for the world
 * spawn point, so this plugin waits for the spawn event and moves the new body with teleport at the same safe point.
 * The clients see the old place for one tick.
 *
 * Settings: the point (x, y as the height, z) and a random spread around it. Only the World mode spawn (team 7) moves.
 * Bots are never moved. The old patch also moved the newspapers and the test items that the
 * World mode puts near the spawn point. This plugin moves players only. */
#include <stdio.h>
#include <string.h>
#include "sv_plugin.h"
#include "sv_game_read.h"
#include "sv_game_write.h"
#include "sv_game_events.h"
#include "sv_config.h"

#define TEAM_WORLD 7

static const SvHost *host;
static const SvGameRead *game;
static const SvGameWrite *out;
static const SvConfig *config;
static struct {
    SvVector point;
    float spread;
    int announce;
} settings;

static float read_float(SvOwner owner, const char *key, float fallback)
{
    float value;
    return config->get_float(owner, key, &value) == SV_OK ? value : fallback;
}

static int read_flag(SvOwner owner, const char *key)
{
    int32_t value;
    return config->get_int(owner, key, &value) == SV_OK && value != 0;
}

static void load_settings(SvOwner owner)
{
    settings.point.x = read_float(owner, "x", 485.0f);
    settings.point.y = read_float(owner, "y", 26.0f);
    settings.point.z = read_float(owner, "z", 655.0f);
    settings.spread = read_float(owner, "spread", 3.0f);
    settings.announce = read_flag(owner, "announce");
}

/* A state for the moments when the host has no game seed yet (SV_STATE from random). */
static uint32_t fallback_state = 0x9e3779b9u;

/* A number from -1 to 1. It uses the random stream of this plugin, or a small xorshift before the game gives the seed. */
static float jitter(SvOwner owner, uint32_t tick)
{
    uint32_t value;
    if (host->random(owner, &value) != SV_OK) {
        fallback_state ^= tick + 0x6d2b79f5u;
        fallback_state ^= fallback_state << 13;
        fallback_state ^= fallback_state >> 17;
        fallback_state ^= fallback_state << 5;
        value = fallback_state;
    }
    return (float)(value & 0xffffu) / 32767.5f - 1.0f;
}

static void on_spawn(SvOwner owner, const SvGameEvent *spawn)
{
    SvPlayerState player;
    SvVector place = settings.point;
    SvResult r;
    memset(&player, 0, sizeof player);
    player.size = sizeof player;
    if (!spawn->player || !spawn->human || game->player(owner, spawn->player, &player) != SV_OK || player.is_bot ||
        player.human != spawn->human)
        return;
    if (player.team != TEAM_WORLD)
        return;
    place.x += jitter(owner, spawn->base.tick) * settings.spread;
    place.z += jitter(owner, spawn->base.tick) * settings.spread;
    r = out->teleport(owner, spawn->human, place);
    if (settings.announce || r != SV_OK) {
        char line[128];
        snprintf(line, sizeof line, "Spawn Selector: %s to %.1f %.1f %.1f, result %d.", player.name, place.x, place.y,
            place.z, (int)r);
        host->log(owner, line);
    }
}

static SvResult SV_CALL on_event(SvOwner owner, const SvEvent *event)
{
    if (event->kind == SV_EVENT_CONFIG)
        load_settings(owner);
    else if (event->kind == SV_EVENT_SPAWN && event->size >= sizeof(SvGameEvent))
        on_spawn(owner, (const SvGameEvent *)event);
    return SV_OK;
}

static SvResult SV_CALL enable(const SvHost *h, SvOwner owner)
{
    SvResult r;
    if (h->abi != SV_PLUGIN_ABI || h->size < SV_HOST_V1_SIZE || !h->get_api)
        return SV_INCOMPATIBLE;
    host = h;
    if ((r = h->get_api(owner, SV_API_GAME_READ, SV_GAME_READ_VERSION, (const void **)&game)) != SV_OK ||
        (r = h->get_api(owner, SV_API_GAME_WRITE, SV_GAME_WRITE_VERSION, (const void **)&out)) != SV_OK ||
        (r = h->get_api(owner, SV_API_CONFIG, SV_CONFIG_VERSION, (const void **)&config)) != SV_OK)
        return r;
    load_settings(owner);
    return h->subscribe(owner, SV_EVENT_SPAWN | SV_EVENT_CONFIG, on_event);
}

SV_EXPORT SvResult SV_CALL sv_plugin_entry(uint32_t abi, SvPlugin *plugin)
{
    if (abi != SV_PLUGIN_ABI || !plugin || plugin->size < sizeof *plugin)
        return SV_INCOMPATIBLE;
    memset(plugin, 0, sizeof *plugin);
    plugin->size = sizeof *plugin;
    plugin->abi = SV_PLUGIN_ABI;
    strcpy(plugin->id, "murilopime.spawn_selector");
    strcpy(plugin->version, "1.0.0");
    plugin->flags = SV_PLUGIN_LIVE;
    plugin->enable = enable;
    return SV_OK;
}
