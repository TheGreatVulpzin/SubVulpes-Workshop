/* Death Rules. A port of "Mensagens de Morte + Morte instantanea" of the old server manager to the public API.
 * One plugin with parts that the administrator turns on or off.
 *
 * Instant death. In the game a body falls at health 0 or less (human_collapsed), bleeds 1 health for each 256 ticks and
 * dies below -4 (human_despawn). That takes about 20 seconds. A body below 25 health is weak too, and below 10 it can look
 * fallen while it still has health. This plugin sets the health of a body at or below kill_health (0 by default, the
 * fallen state of the game) to -5, so the game runs its normal death at the next simulation pass: the death tax, the
 * body that stays, and the death event with the last attacker. log_kills writes each one.
 *
 * A body dies only when it is fallen on two plugin ticks in a row. /imortal of the admin commands (official or user copy)
 * puts the health back to 100 on every tick, but the host calls plugins in the order of plugins.ini, so this plugin may
 * look before that happens. On the next tick the immortal body is up again and stays alive, whatever the order, with no
 * change to the admin commands. The cost is one tick (1/60 s). A body whose player has the god mode flag is spared too.
 *
 * No respawn wait. After a death the game keeps the player in the dead body until its death timer falls from 3600 to
 * below 2700 (human_despawn): 900 ticks, about 15 seconds, before the respawn menu. With skip_respawn_wait this plugin
 * writes the property human.despawn to 2699 after the death event, and the game releases the player on the next
 * simulation pass with its normal death tax. It touches only the bodies of real players that are dead (health below -4).
 * A server without human.despawn (before SubVulpes 0.3.0) keeps the respawn wait.
 *
 * /imortal heals its body on every tick, but a fall or a car hit gives 120 damage for each bone that hits the ground at
 * speed (human_levelcontacts), on every tick while the body slides. If this plugin runs before /imortal it can see that
 * body dead, and an early release would let the next slide kill it for good. So a body is released only when it is dead
 * on two plugin ticks in a row and at rest (bone 0 at 0.25 or less, below the speed of a ground hit). A healed immortal
 * body at rest is never dead on a tick. A body that never rests (in a moving car) goes 2 seconds after its death.
 *
 * Death messages. The game posts the death event once for each body with a player. The plugin sends one server message:
 * "KILLER killed VICTIM" when the game knows the attacker, or "VICTIM died". A death with no real player in it (a bot that
 * kills a bot, a bot that falls) gives no message unless bot_deaths is on. */
#include <stdio.h>
#include <string.h>
#include "sv_plugin.h"
#include "sv_game_read.h"
#include "sv_game_write.h"
#include "sv_game_props.h"
#include "sv_game_events.h"
#include "sv_config.h"

#define DEAD_HEALTH (-5)
/* human_despawn: the timer starts at 3600 (the death event comes then) and the player goes below 2700. */
#define TIMER_AT_DEATH 3600
#define TIMER_RELEASE 2700
/* A body that keeps moving is released this many ticks after its death anyway (2 seconds). */
#define RELEASE_MOVING_AFTER 120
/* human_levelcontacts: bone 0 above this speed hurts the body when it touches the ground. */
#define GROUND_HIT_SPEED 0.25f
/* The fallen (and dead) bodies of the last tick. More than this many at once wait one more tick. */
#define FALLEN_MAX 128

static const SvHost *host;
static const SvGameRead *game;
static const SvGameWrite *out;
static const SvGameProps *props;
static const SvConfig *config;
static uint32_t prop_health;
/* human.despawn of a server that has it, 0 when it was not looked for yet, UINT32_MAX when the server has none. */
static uint32_t prop_death_timer;
static struct {
    int instant_death, skip_respawn_wait, death_messages, bot_deaths, log_kills;
    int32_t kill_health;
} settings;
static struct {
    uint32_t instant, spared, released, messages;
} counts;
static SvEntity fallen[FALLEN_MAX], fallen_next[FALLEN_MAX];
static uint32_t fallen_count, fallen_next_count;
static SvEntity dead_bodies[FALLEN_MAX], dead_next[FALLEN_MAX];
static uint32_t dead_count, dead_next_count;
static int despawn_missing_logged;

static int read_flag(SvOwner owner, const char *key, int fallback)
{
    int32_t value;
    return config->get_int(owner, key, &value) == SV_OK ? value != 0 : fallback;
}

static void load_settings(SvOwner owner)
{
    settings.instant_death = read_flag(owner, "instant_death", 1);
    settings.skip_respawn_wait = read_flag(owner, "skip_respawn_wait", 1);
    settings.death_messages = read_flag(owner, "death_messages", 1);
    settings.bot_deaths = read_flag(owner, "bot_deaths", 0);
    settings.log_kills = read_flag(owner, "log_kills", 0);
    if (config->get_int(owner, "kill_health", &settings.kill_health) != SV_OK)
        settings.kill_health = 0;
}

static int read_player(SvOwner owner, SvEntity entity, SvPlayerState *player)
{
    memset(player, 0, sizeof *player);
    player->size = sizeof *player;
    return entity && game->player(owner, entity, player) == SV_OK;
}

static int read_human(SvOwner owner, SvEntity entity, SvHumanState *human)
{
    memset(human, 0, sizeof *human);
    human->size = sizeof *human;
    return entity && game->human(owner, entity, human) == SV_OK;
}

static const char *name_of(SvOwner owner, const SvHumanState *human, SvPlayerState *player)
{
    return read_player(owner, human->player, player) ? player->name : "a body with no player";
}

/* ---- Instant death ---- */

/* 1 when the player of the body has the god mode flag. */
static int god_mode(SvOwner owner, const SvHumanState *human)
{
    SvPlayerState player;
    return read_player(owner, human->player, &player) && player.godmode;
}

/* 1 when the body is in the list of the last tick. */
static int in_list(const SvEntity *list, uint32_t count, SvEntity human)
{
    uint32_t i;
    for (i = 0; i < count; ++i)
        if (list[i] == human) return 1;
    return 0;
}

static int was_fallen(SvEntity human)
{
    return in_list(fallen, fallen_count, human);
}

static void kill_fallen(SvOwner owner, const SvHumanState *human)
{
    SvValue dead;
    SvResult r;
    if (god_mode(owner, human)) {
        counts.spared++;
        return;
    }
    if (!was_fallen(human->entity)) {
        /* First fallen tick: wait one tick, so /imortal can put the health back. */
        if (fallen_next_count < FALLEN_MAX) fallen_next[fallen_next_count++] = human->entity;
        return;
    }
    /* Property ids need a ready world, so they are found on the first use. */
    if (!prop_health && props->find(owner, "human.health", &prop_health) != SV_OK) {
        prop_health = 0;
        return;
    }
    dead.i = DEAD_HEALTH;
    r = props->set(owner, prop_health, human->entity, 0, dead);
    if (r == SV_OK)
        counts.instant++;
    if (settings.log_kills || r != SV_OK) {
        SvPlayerState player;
        char line[128];
        snprintf(line, sizeof line, "Death Rules: instant death of %s at health %d, result %d.",
            name_of(owner, human, &player), (int)human->health, (int)r);
        host->log(owner, line);
    }
}

/* ---- No respawn wait ---- */

/* 1 when bone 0 is slow enough that the next simulation pass gives no ground hit. */
static int at_rest(SvOwner owner, const SvHumanState *human)
{
    SvBoneState bone;
    float speed2;
    memset(&bone, 0, sizeof bone);
    bone.size = sizeof bone;
    if (game->bone(owner, human->entity, 0, &bone) != SV_OK)
        return 0;
    speed2 = bone.velocity.x * bone.velocity.x + bone.velocity.y * bone.velocity.y + bone.velocity.z * bone.velocity.z;
    return speed2 <= GROUND_HIT_SPEED * GROUND_HIT_SPEED;
}

static void release(SvOwner owner, const SvHumanState *human)
{
    SvPlayerState player;
    SvValue value;
    char line[128];
    /* Only a dead body of a real player, after the death event (3600) and before the game releases it (2700). */
    if (!read_player(owner, human->player, &player) || player.is_bot || player.human != human->entity ||
        human->despawn_counter >= TIMER_AT_DEATH || human->despawn_counter < TIMER_RELEASE)
        return;
    /* Dead on two ticks in a row, and at rest or long enough dead: see the comment at the top. */
    if (dead_next_count < FALLEN_MAX) dead_next[dead_next_count++] = human->entity;
    if (!in_list(dead_bodies, dead_count, human->entity))
        return;
    if (!at_rest(owner, human) && human->despawn_counter > TIMER_AT_DEATH - RELEASE_MOVING_AFTER)
        return;
    if (!prop_death_timer && props->find(owner, "human.despawn", &prop_death_timer) != SV_OK)
        prop_death_timer = UINT32_MAX;
    if (prop_death_timer == UINT32_MAX) {
        if (!despawn_missing_logged) {
            host->log(owner, "Death Rules: this server has no human.despawn (it needs SubVulpes 0.3.0 or later), so the respawn wait stays.");
            despawn_missing_logged = 1;
        }
        return;
    }
    value.i = TIMER_RELEASE - 1;
    if (props->set(owner, prop_death_timer, human->entity, 0, value) != SV_OK)
        return;
    counts.released++;
    if (settings.log_kills) {
        snprintf(line, sizeof line, "Death Rules: %s can respawn now.", player.name);
        host->log(owner, line);
    }
}

/* ---- The pass over the bodies ---- */

static void scan_bodies(SvOwner owner)
{
    SvEntity page[SV_ENTITY_PAGE_MAX];
    uint32_t cursor = 0, next = 0, count = 0, i;
    fallen_next_count = 0;
    dead_next_count = 0;
    /* The final cursor gives an empty page and the same cursor, so a page with no progress ends the scan. */
    while (game->entities(owner, SV_ENTITY_HUMAN, cursor, page, SV_ENTITY_PAGE_MAX, &count, &next) == SV_OK) {
        for (i = 0; i < count; ++i) {
            SvHumanState human;
            if (!read_human(owner, page[i], &human))
                continue;
            if (human.health <= DEAD_HEALTH) {
                if (settings.skip_respawn_wait)
                    release(owner, &human);
            } else if (human.health <= settings.kill_health && settings.instant_death) {
                kill_fallen(owner, &human);
            }
        }
        if (next == cursor)
            break;
        cursor = next;
    }
    memcpy(fallen, fallen_next, fallen_next_count * sizeof fallen[0]);
    fallen_count = fallen_next_count;
    memcpy(dead_bodies, dead_next, dead_next_count * sizeof dead_bodies[0]);
    dead_count = dead_next_count;
}

/* ---- Death messages ---- */

/* The player of a human, or 0. */
static int player_of_human(SvOwner owner, SvEntity human, SvPlayerState *player)
{
    SvHumanState body;
    return read_human(owner, human, &body) && read_player(owner, body.player, player);
}

/* The name for a message. Traffic bots have an empty name, so they show as "an NPC" ("An NPC" at the start). */
static const char *shown_name(const SvPlayerState *player, int first)
{
    if (player->name[0])
        return player->name;
    if (player->is_bot)
        return first ? "An NPC" : "an NPC";
    return first ? "Someone" : "someone";
}

static void announce(SvOwner owner, const SvGameEvent *death)
{
    SvPlayerState victim, killer;
    int has_victim, has_killer;
    char text[64];
    memset(&killer, 0, sizeof killer);
    has_victim = read_player(owner, death->player, &victim);
    has_killer = death->actor && death->actor != death->human && player_of_human(owner, death->actor, &killer);
    if (!has_victim)
        return;
    if (!settings.bot_deaths && victim.is_bot && (!has_killer || killer.is_bot))
        return;
    /* A message has at most 63 bytes, so each name keeps at most 27 of its 31 characters. */
    if (has_killer)
        snprintf(text, sizeof text, "%.27s killed %.27s", shown_name(&killer, 1), shown_name(&victim, 0));
    else
        snprintf(text, sizeof text, "%.31s died", shown_name(&victim, 1));
    if (out->message(owner, SV_MESSAGE_SERVER, text) == SV_OK)
        counts.messages++;
}

static SvResult SV_CALL on_event(SvOwner owner, const SvEvent *event)
{
    if (event->kind == SV_EVENT_CONFIG) {
        load_settings(owner);
        fallen_count = dead_count = 0;
    } else if (event->kind == SV_EVENT_TICK && (settings.instant_death || settings.skip_respawn_wait)) {
        scan_bodies(owner);
    } else if (event->kind == SV_EVENT_DEATH && settings.death_messages && event->size >= sizeof(SvGameEvent)) {
        announce(owner, (const SvGameEvent *)event);
    }
    return SV_OK;
}

/* ---- Console command ---- */

/* "deaths": the state of the plugin. It changes nothing. */
static SvResult SV_CALL deaths_command(SvOwner owner, uint64_t actor, const char *arguments)
{
    char line[256];
    (void)actor;
    (void)arguments;
    snprintf(line, sizeof line,
        "Death Rules: instant death %s at health %d or less, no respawn wait %s, messages %s, bot deaths %s. "
        "%u instant deaths, %u spared, %u released, %u messages.",
        settings.instant_death ? "on" : "off", (int)settings.kill_health, settings.skip_respawn_wait ? "on" : "off",
        settings.death_messages ? "on" : "off", settings.bot_deaths ? "on" : "off",
        counts.instant, counts.spared, counts.released, counts.messages);
    return host->log(owner, line);
}

static SvResult SV_CALL enable(const SvHost *h, SvOwner owner)
{
    SvResult r;
    if (h->abi != SV_PLUGIN_ABI || h->size < SV_HOST_V1_SIZE || !h->get_api)
        return SV_INCOMPATIBLE;
    host = h;
    if ((r = h->get_api(owner, SV_API_GAME_READ, SV_GAME_READ_VERSION, (const void **)&game)) != SV_OK ||
        (r = h->get_api(owner, SV_API_GAME_WRITE, SV_GAME_WRITE_VERSION, (const void **)&out)) != SV_OK ||
        (r = h->get_api(owner, SV_API_GAME_PROPS, SV_GAME_PROPS_VERSION, (const void **)&props)) != SV_OK ||
        (r = h->get_api(owner, SV_API_CONFIG, SV_CONFIG_VERSION, (const void **)&config)) != SV_OK)
        return r;
    prop_health = 0;
    prop_death_timer = 0;
    memset(&counts, 0, sizeof counts);
    fallen_count = dead_count = 0;
    despawn_missing_logged = 0;
    load_settings(owner);
    if ((r = h->command(owner, "deaths", SV_COMMAND_LOCAL, deaths_command)) != SV_OK)
        return r;
    return h->subscribe(owner, SV_EVENT_TICK | SV_EVENT_DEATH | SV_EVENT_CONFIG, on_event);
}

SV_EXPORT SvResult SV_CALL sv_plugin_entry(uint32_t abi, SvPlugin *plugin)
{
    if (abi != SV_PLUGIN_ABI || !plugin || plugin->size < sizeof *plugin)
        return SV_INCOMPATIBLE;
    memset(plugin, 0, sizeof *plugin);
    plugin->size = sizeof *plugin;
    plugin->abi = SV_PLUGIN_ABI;
    strcpy(plugin->id, "murilopime.death_rules");
    strcpy(plugin->version, "1.0.0");
    plugin->flags = SV_PLUGIN_LIVE;
    plugin->enable = enable;
    return SV_OK;
}
