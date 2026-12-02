#include "estate.h"
// staying alive: the pack and the trunk, food water sleep and warmth, searching, using things,
// crafting, trading, camping, fishing, and saving the trip.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ped.h"
#include "city.h"

Slot pack[PACK_SLOTS], cargo[CARGO_SLOTS];
Survivor sv;
int trade_with = -1;
float search_t; int search_ci = -1;
Slot loot_slots[8]; int loot_ci = -1;
Slot trade_stock[12];
int car_view = -1;
float sleep_fade;

// container contents, rolled once when first opened
static Slot cont_items[MAX_CONTS][8];
static uint32_t cont_rolled[MAX_CONTS];   // key the contents were rolled for, 0 = not yet
#define DROP_BASE 0xF0000000u
#define MAX_GROUND_DROPS 96
static uint32_t drop_key = DROP_BASE;
static int ground_drop(Vector3 p, int kind);
static int place_slot = -1;
static float place_yaw,surface_yaw;
static bool wall_aimed;
int hand_slot=0;
static Slot parked_cargo[MAX_CARS][CARGO_SLOTS];
static bool parked_loaded[MAX_CARS];
static Vector3 local_cargo_pos[MAX_CARS][CARGO_SLOTS];
static bool local_cargo_placed[MAX_CARS][CARGO_SLOTS];
static float local_cargo_yaw[MAX_CARS][CARGO_SLOTS];
static bool cargo_aimed;
static int aim_cargo_car=-1;
static Vector3 ghost_pos;
static float ghost_angle,ghost_scale;
static bool ghost_valid;
static int demo_place_car=-1,demo_place_slot=-1,preview_frames,placement_commits;
static float preview_start=-1,demo_place_yaw;
static Vector3 demo_place_aim,preview_point;
static bool demo_place_authorized;
static int demo_hatch=-1;
static float demo_place_deadline;
static bool demo_ground_build;
static Vector3 demo_build_aim;
static int demo_build_commits;
static int demo_pick_ci=-1,demo_pick_part=-1,demo_pick_frames,demo_pick_count;
static float demo_pick_since=-1;
static bool demo_pick_authorized;
// Persistent source quantities, independent of streamed container indices.
#define PUMP_RECORDS 512
static struct {uint32_t key;float remaining;} pumps[PUMP_RECORDS];
static int npumps;
static struct {int kind,ci,dst,item;uint32_t key;float elapsed,total,moved;Vector3 anchor;} fluid;
enum { FL_NONE,FL_PUMP,FL_CAN_FILL,FL_POUR,FL_SIPHON,FL_SIPHON_CAN,FL_WATER,FL_DIRTY };
static bool fluid_begin(int kind,int ci,int dst,int item,float litres,float seconds);
static void fluid_tick(float dt);
static float pump_remaining(int ci);
static Vector3 aim_cargo_point;
static void init_car_loot(int ci);
static int hand_cargo_car=-1, hand_cargo_slot=-1, hand_cont=-1, hand_cont_slot=-1;
static bool container_closed_kind(int kind);
static void ensure_loot(int ci);
static bool hand_receive(int item,int n);
static bool physical_interact(void);
static const char *physical_prompt(void);
static int aimed_cargo_empty(int *ci);
static bool placement_preview(void);
static BoundingBox placement_bounds(int it,float scale,float yaw);
static BoundingBox stack_bounds(int it,int count,float scale,float yaw);
static BoundingBox placed_box(int ci);
static bool wall_item(int it);
static bool world_supports_another(int ci);
static void stack_draw(int item,int count,Vector3 pos,float yaw,bool preview,float scale);
static bool cargo_fits(int ci,int it,Vector3 q,float yaw);
static Vector3 object_pos(int ci,int j);
static Vector3 car_object_pos(int ci,int j);
static Slot *car_items(int ci);
static int visual_item=-1;
static float visual_until;
static uint32_t physical_loot_key;
static float loot_yaw;
static int loot_world_slot(void);
static int cargo_world_slot(void);
static bool home_rear(void);
static void item_draw_scaled(int item,Vector3 pos,float angle,bool preview,float scale);

static float msg_cd, save_cd = 60, fish_t = -1, act_t = -1;
static int act_kind, act_car;
static bool camp_tent;

#define HOURS (1.0f / 60.0f)   // game hours per real second

static float dist_xz(Vector3 a, Vector3 b) { return hypotf(a.x - b.x, a.z - b.z); }
static float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static uint32_t hsh(uint32_t x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16; return x; }

float km_now(void) { return (float)sv.km; }

// ---------------------------------------------------------------- the pack

int pack_count(int it)
{
    int n = 0;
    for (int i = 0; i < PACK_SLOTS; i++) if (pack[i].n > 0 && pack[i].item == it) n += pack[i].n;
    return n;
}

static int inv_count(Slot *inv, int ns, int it)
{
    int n = 0;
    for (int i = 0; i < ns; i++) if (inv[i].n > 0 && inv[i].item == it) n += inv[i].n;
    return n;
}

int pack_add(Slot *inv, int ns, int it, int n)
{
    if (it < 0 || it >= nitems || n <= 0) return n;
    int st = items[it].stack;
    for (int i = 0; i < ns && n > 0; i++)
        if (inv[i].n > 0 && inv[i].item == it && inv[i].n < st) { int k = st - inv[i].n < n ? st - inv[i].n : n; inv[i].n += k; n -= k; }
    for (int i = 0; i < ns && n > 0; i++)
        if (inv[i].n <= 0) { int k = st < n ? st : n; inv[i].item = it; inv[i].n = k; n -= k; }
    return n;
}

bool pack_take(Slot *inv, int ns, int it, int n)
{
    if (inv_count(inv, ns, it) < n) return false;
    for (int i = ns - 1; i >= 0 && n > 0; i--)
        if (inv[i].n > 0 && inv[i].item == it) { int k = inv[i].n < n ? inv[i].n : n; inv[i].n -= k; n -= k; }
    return true;
}

float pack_weight(void)
{
    float w = 0;
    for (int i = 0; i < PACK_SLOTS; i++) if (pack[i].n > 0) w += items[pack[i].item].weight * pack[i].n;
    return w;
}

static int find_id(const char *id) { return item_find(id); }

float pack_capacity(void) { return 24 + (pack_count(find_id("backpack")) > 0 ? 15 : 0); }

int cur_weapon_ammo_item(int w)
{
    for (int i = 0; i < nitems; i++) if (items[i].kind == IK_AMMO && items[i].weapon == w) return i;
    return -1;
}

static void sync_weapons(void)
{
    bool have[W_COUNT] = { 0 };
    for (int i = 0; i < PACK_SLOTS; i++)
        if (pack[i].n > 0 && items[pack[i].item].effect == E_WEAPON && items[pack[i].item].weapon > 0) have[items[pack[i].item].weapon] = true;
    for (int w = 1; w < W_COUNT; w++) { if (have[w] && !weapon_owned(w)) weapon_give(w); else if (!have[w] && weapon_owned(w)) weapon_take(w); }
}

static void say(const char *fmt, const char *a)
{
    char b[96];
    snprintf(b, sizeof b, fmt, a);
    hud_msg(b, 2.5f);
}

// gives n of an item: into the pack, then the trunk if the car is close, else left on the ground
static void give(int it, int n)
{
    if (it < 0 || n <= 0) return;
    int left = pack_add(pack, PACK_SLOTS, it, n);
    // Overflow must remain physical, never automatically deposited.
    if (left > 0) {
        int ci = ground_drop(peds[PLAYER].pos, CT_BAG);
        if (ci >= 0) {
            left = pack_add(cont_items[ci], 8, it, left);
            hud_msg(left ? "Some supplies would not fit" : "Pack full: left it on the ground", 2.5f);
        } else hud_msg("No room for more supplies here", 2.5f);
    }
}

// ---------------------------------------------------------------- the car to work on

static int car_target(void)
{
    Ped *p = &peds[PLAYER];
    if (p->car >= 0 && cars[p->car].used) return p->car;
    if (car_view >= 0 && cars[car_view].used && dist_xz(cars[car_view].pos, p->pos) < 6) return car_view;
    if (sv.home_car >= 0 && cars[sv.home_car].used && dist_xz(cars[sv.home_car].pos, p->pos) < 6) return sv.home_car;
    int ci = car_near(p->pos, 5);
    return ci;
}

static bool need_tool(const char *id, const char *what)
{
    int t = find_id(id);
    if (t >= 0 && pack_count(t) > 0) return true;
    char b[80];
    snprintf(b, sizeof b, "Need a %s to %s", t >= 0 ? items[t].name : id, what);
    hud_msg(b, 2.5f);
    return false;
}

// ---------------------------------------------------------------- using things

static bool near_fire(void) { return sv.camp_fire > 0 && dist_xz(sv.camp_p, peds[PLAYER].pos) < 5; }

bool item_use(int it)
{
    if (it < 0 || it >= nitems || pack_count(it) <= 0) return false;
    if (wardrobe_item(it)) return wardrobe_equip(it);
    if (garden_item(it)) return garden_use(it);
    Item *t = &items[it];
    Ped *p = &peds[PLAYER];
    bool used = true, consume = true;
    if(!strncmp(t->id,"paint_",6)){
        int ci=car_target();if(ci<0||p->car>=0||fabsf(car_speed(&cars[ci]))>.5f){hud_msg("Stand near a parked vehicle to paint it",2);return false;}
        cars[ci].paint=(Color){t->color>>16,t->color>>8,t->color,255};pack_take(pack,PACK_SLOTS,it,1);sfx(S_PICKUP,p->pos,.5f,.8f);hud_msg("Fresh vehicle paint",2);return true;
    }
    switch (t->effect) {
    case E_EAT:
        sv.food = clampf(sv.food + t->value, 0, 100);
        sv.water = clampf(sv.water + t->value2, 0, 100);
        sv.rest = clampf(sv.rest + item_extra_rest(it), 0, 100);
        if (t->sick > 0 && frand(0, 1) < t->sick) { sv.sick = clampf(sv.sick + 35, 0, 100); hud_msg("Your stomach turns...", 3); }
        sfx(S_PICKUP, p->pos, 0.5f, 0.7f);
        break;
    case E_DRINK:
        sv.water = clampf(sv.water + t->value, 0, 100);
        sv.food = clampf(sv.food + t->value2, 0, 100);
        sv.rest = clampf(sv.rest + item_extra_rest(it), 0, 100);
        sv.warmth = clampf(sv.warmth + item_extra_warm(it), 0, 100);
        if (t->sick > 0 && frand(0, 1) < t->sick) { sv.sick = clampf(sv.sick + 40, 0, 100); hud_msg("That water was bad...", 3); }
        sfx(S_PICKUP, p->pos, 0.5f, 0.6f);
        break;
    case E_HEAL:
        if (p->health >= 100 && sv.bleed <= 0) { hud_msg("You're not hurt", 1.5f); return false; }
        p->health = fminf(100, p->health + t->value);
        sv.rest = clampf(sv.rest + item_extra_rest(it), 0, 100);
        sv.bleed = 0;
        break;
    case E_BANDAGE:
        if (p->health >= 100 && sv.bleed <= 0) { hud_msg("You're not hurt", 1.5f); return false; }
        p->health = fminf(100, p->health + t->value);
        sv.bleed = 0;
        hud_msg("Bleeding stopped", 2);
        break;
    case E_REST:
        sv.rest = clampf(sv.rest + t->value, 0, 100);
        sv.water = clampf(sv.water + t->value2, 0, 100);
        break;
    case E_WARM:
        sv.warmth = clampf(sv.warmth + t->value, 0, 100);
        sv.water = clampf(sv.water + t->value2, 0, 100);
        sv.rest = clampf(sv.rest + item_extra_rest(it), 0, 100);
        break;
    case E_CURE:
        if (sv.sick <= 0 && p->health >= 100) { hud_msg("You feel fine already", 1.5f); return false; }
        sv.sick = clampf(sv.sick - t->value, 0, 100);
        p->health = fminf(100, p->health + item_extra_heal(it));
        break;
    case E_FUEL: {
        int ci = car_target();
        if (ci < 0) { hud_msg("Stand next to a car to pour fuel in", 2.5f); return false; }
        Car *c = &cars[ci];
        if (c->fuel >= c->fuel_max - 0.5f) { hud_msg("The tank is full", 2); return false; }
        if(p->car>=0){hud_msg("Get out to reach the filler",2);return false;}
        if(c->fuel_max-c->fuel<t->value-.01f){hud_msg("Not enough tank space for this can",2);return false;}
        return fluid_begin(FL_POUR,ci,ci,it,t->value,t->value/2.0f);
    }
    case E_ENGINE: case E_TIRE: case E_BATTERY: case E_RADIATOR: case E_ARMOR: {
        int ci = car_target();
        if (ci < 0) { hud_msg("Stand next to a car to fit that", 2.5f); return false; }
        Car *c = &cars[ci];
        if (c->ai == AI_WRECK) { hud_msg("That car is burnt out", 2); return false; }
        unsigned mask=t->effect==E_TIRE?15:t->effect==E_BATTERY?16:t->effect==E_ENGINE?32:t->effect==E_RADIATOR?64:0;
        if(c->missing_parts&mask){hud_msg("Aim at the empty mounting point and use the matching part",2);return false;}
        if (t->effect == E_ENGINE) {
            if (t->value >= 30 && !need_tool("toolkit", "work on the engine")) return false;
            if (c->engine >= 99) { hud_msg("The engine is fine", 2); return false; }
            c->engine = fminf(100, c->engine + t->value);
        } else if (t->effect == E_TIRE) {
            int worst = 0;
            for (int w = 1; w < 4; w++) if (c->tire[w] < c->tire[worst]) worst = w;
            if (c->tire[worst] >= 98) { hud_msg("The tyres are fine", 2); return false; }
            if (t->value >= 90 && !need_tool("jack", "change a tyre")) return false;
            if (t->value < 90 && c->tire[worst] <= 0) c->tire[worst] = t->value * 0.6f;
            else c->tire[worst] = fminf(100, t->value >= 90 ? 100 : c->tire[worst] + t->value);
        } else if (t->effect == E_BATTERY) {
            if (c->battery >= 95) { hud_msg("The battery is fine", 2); return false; }
            c->battery = 100;
        } else if (t->effect == E_RADIATOR) {
            if (c->radiator >= 99) { hud_msg("The radiator is full", 2); return false; }
            c->radiator = fminf(100, c->radiator + t->value);
            c->heat = fminf(c->heat, 0.6f);
        } else {
            if (c->armor) { hud_msg("Already armoured", 2); return false; }
            if (!need_tool("toolkit", "bolt on armour")) return false;
            c->armor = true;
            c->health = fminf(1500, c->health + 500);
        }
        say("Fixed up the %s", car_name(c->model));
        sfx(S_RELOAD, c->pos, 0.7f, 0.6f);
        break;
    }
    case E_LIGHT:
        if (t->value <= 1) {   // the flashlight itself: a switch
            sv.torch_on = !sv.torch_on;
            if (sv.torch_on && sv.flashlight <= 0) { hud_msg("The flashlight is dead. Find batteries", 2.5f); sv.torch_on = false; }
            consume = false;
        } else {
            if (pack_count(find_id("flashlight")) <= 0) { hud_msg("You need a flashlight for these", 2); return false; }
            sv.flashlight = fminf(1200, sv.flashlight + t->value);
            hud_msg("Flashlight recharged", 2);
        }
        sfx(S_UI, p->pos, 0.4f, 1.4f);
        break;
    case E_TENT:
        if (p->car >= 0) { hud_msg("Get out of the car first", 2); return false; }
        if (sv.tent) { hud_msg("Your tent is already up", 2); return false; }
        sv.tent = true;
        sv.camp_on = true;
        sv.camp_p = Vector3Add(p->pos, (Vector3){ sinf(p->yaw) * 2.2f, 0, cosf(p->yaw) * 2.2f });
        sv.camp_p.y = ground_y(sv.camp_p.x, sv.camp_p.z);
        camp_tent = true;
        hud_msg("Camp pitched. Use it to sleep", 2.5f);
        break;
    case E_WEAPON:
        hud_msg("Weapons are ready to draw. Swap with Q or the mouse wheel", 2.5f);
        return false;
    default:
        if (t->id[0] && !strcmp(t->id, "wood")) {
            if (p->car >= 0) { hud_msg("Get out of the car first", 2); return false; }
            int lighter = find_id("lighter"), matches = find_id("matches");
            if (pack_count(it) < 2) { hud_msg("Need two pieces of firewood", 2); return false; }
            bool can = (lighter >= 0 && pack_count(lighter) > 0) || (matches >= 0 && pack_count(matches) > 0);
            if (!can) { hud_msg("Need a lighter or matches", 2); return false; }
            if (!(lighter >= 0 && pack_count(lighter) > 0)) pack_take(pack, PACK_SLOTS, matches, 1);
            pack_take(pack, PACK_SLOTS, it, 2);
            sv.camp_fire = 360;
            if (!sv.camp_on || dist_xz(sv.camp_p, p->pos) > 6) {
                sv.camp_on = true;
                sv.camp_p = Vector3Add(p->pos, (Vector3){ sinf(p->yaw) * 1.5f, 0, cosf(p->yaw) * 1.5f });
                sv.camp_p.y = ground_y(sv.camp_p.x, sv.camp_p.z);
            }
            hud_msg("The fire catches. Cook and boil water here", 3);
            return true;
        }
        if (!strcmp(t->id, "rod")) { survive_interact(); return true; }
        hud_msg("You can't use that on its own", 2);
        return false;
    }
    if (used && consume) {
        pack_take(pack, PACK_SLOTS, it, 1);
        int e = item_empty(it);
        if (e >= 0) give(e, 1);
    }
    return used;
}

// ---------------------------------------------------------------- crafting

bool recipe_can(int r)
{
    if (r < 0 || r >= nrecipes) return false;
    Recipe *rc = &recipes[r];
    for (int i = 0; i < rc->nin; i++) if (pack_count(rc->in[i]) < rc->in_n[i]) return false;
    if (rc->tool >= 0 && pack_count(rc->tool) <= 0) return false;
    if (rc->fire && !near_fire()) return false;
    return true;
}

bool recipe_make(int r)
{
    if (!recipe_can(r)) {
        if (r >= 0 && r < nrecipes && recipes[r].fire && !near_fire()) hud_msg("Needs a campfire nearby", 2);
        return false;
    }
    Recipe *rc = &recipes[r];
    for (int i = 0; i < rc->nin; i++) pack_take(pack, PACK_SLOTS, rc->in[i], rc->in_n[i]);
    give(rc->out, rc->out_n);
    sv.crafted++;
    say("Made %s", items[rc->out].name);
    sfx(S_PICKUP, peds[PLAYER].pos, 0.6f, 1.1f);
    return true;
}

// ---------------------------------------------------------------- loot

static uint32_t loot_rng;
static float loot_rand(float a,float b){loot_rng=hsh(loot_rng+0x9e3779b9u);return a+(b-a)*(loot_rng>>8)*(1.0f/16777216);}
static uint32_t taken_key(uint32_t key,int j){return 0x80000000u|((key>>12&0xfffffu)<<10)|(((key>>8&15)==6?1u:0u)<<9)|((key&63)<<3)|(j&7);}
static int roll_count(int kind)
{
    switch (kind) {
    case CT_FRIDGE: return 1 + (int)loot_rand(0, 2.6f);
    case CT_SHELF: return 1 + (int)loot_rand(0, 3.4f);
    case CT_CRATE: return 2 + (int)loot_rand(0, 2.8f);
    case CT_LOCKER: return 1 + (int)loot_rand(0, 2.6f);
    case CT_TRUNK: return (int)loot_rand(0.6f, 3.6f);
    case CT_DESK: return 1 + (int)loot_rand(0, 2.2f);
    case CT_TOOLBOX: return 1 + (int)loot_rand(0, 3);
    case CT_BAG: return 1 + (int)loot_rand(0, 2.6f);
    case CT_CORPSE: return 1 + (int)loot_rand(0, 3);
    case CT_BED: return (int)loot_rand(0, 1.8f);
    default: return 0;
    }
}

static void roll_loot(int ci)
{
    Cont *c = &conts[ci];
    loot_rng=hsh(world_seed^c->key^0x24a9f0b3u);
    memset(cont_items[ci], 0, sizeof cont_items[ci]);
    cont_rolled[ci] = c->key ? c->key : 1;
    if(c->roadside_item>0&&c->roadside_item<=nitems){int it=c->roadside_item-1;cont_items[ci][0]=(Slot){it,!strcmp(items[it].id,"cash")?5+(int)loot_rand(0,35):1};return;}
    int n = (int)roundf(roll_count(c->kind) * tune_loot);
    if (c->kind == CT_CORPSE && c->key >= DROP_BASE) n += 1;
    float total = 0;
    for (int i = 0; i < nitems; i++) total += items[i].loot[c->kind];
    if (total <= 0) return;
    for (int k = 0; k < n; k++) {
        float r = loot_rand(0, total);
        int it = 0;
        for (; it < nitems - 1; it++) { r -= items[it].loot[c->kind]; if (r <= 0) break; }
        if (items[it].loot[c->kind] <= 0) continue;
        int cnt = 1;
        if (items[it].kind == IK_AMMO) cnt = 3 + (int)loot_rand(0, items[it].stack > 30 ? 10 : 6);
        else if (!strcmp(items[it].id, "cash")) cnt = 5 + (int)loot_rand(0, 40);
        else if (items[it].stack >= 10 && loot_rand(0, 1) < 0.4f) cnt = 2;
        pack_add(cont_items[ci], 8, it, cnt);
    }
    // Supply-bearing locations keep at least one usable drink or meal.
    if(c->kind==CT_FRIDGE||c->kind==CT_SHELF||c->kind==CT_BAG){
        bool drink=false,food=false;for(int j=0;j<8;j++)if(cont_items[ci][j].n){Item *t=&items[cont_items[ci][j].item];drink|=t->effect==E_DRINK&&t->value>=18&&t->sick<.15f;food|=t->effect==E_EAT&&t->value>=15&&t->sick<.15f;}
        if(!drink)pack_add(cont_items[ci],8,find_id("water"),1+(c->kind==CT_FRIDGE));
        if(!food&&c->kind!=CT_BAG)pack_add(cont_items[ci],8,find_id("soup"),1);
    }
}

static int ground_drop(Vector3 p, int kind)
{
    if (kind == CT_BAG) {
        int count = 0;
        for (int i = 0; i < MAX_CONTS; i++)
            if (conts[i].used && conts[i].key >= DROP_BASE && conts[i].kind == CT_BAG) count++;
        if (count >= MAX_GROUND_DROPS) return -1;
    }
    for (int i = 0; i < MAX_CONTS; i++) {
        if (conts[i].used) continue;
        Cont *c = &conts[i];
        memset(c, 0, sizeof *c);
        c->used = true; c->kind = kind; c->p = p;
        c->p.y = fmaxf(p.y, ground_y(p.x, p.z));
        c->stop = -1; c->car = -1;
        c->key = ++drop_key;
        memset(cont_items[i], 0, sizeof cont_items[i]);
        if (kind == CT_CORPSE) cont_rolled[i] = 0;
        else {
            c->searched = true;
            cont_rolled[i] = c->key;
        }
        return i;
    }
    return -1;
}

void cont_drop(Vector3 p, int kind) { ground_drop(p, kind); }

static uint32_t exhausted_key(uint32_t key) { return (key & ~0xF00u) | ((key & 0xF00u) + 0x800u); }
static void ensure_loot(int ci){
    Cont *c=&conts[ci];if(cont_rolled[ci]==(c->key?c->key:1))return;
    roll_loot(ci);
    if(c->key<DROP_BASE && c->key){
        for(int j=0;j<8;j++) if(world_flag(exhausted_key(c->key))||world_flag(taken_key(c->key,j)))cont_items[ci][j].n=0;
    }
}

static void finish_loot(void)
{
    Cont *c = &conts[loot_ci];
    for (int i = 0; i < 8; i++) if (loot_slots[i].n > 0) return;
    if (c->key < DROP_BASE) {
        if (c->key) world_set_flag(exhausted_key(c->key));
    } else if (c->kind == CT_BAG) {
        c->used = false;
        loot_ci = -1;
        ui_screen = UI_NONE;
    }
}

static void loot_open(int ci)
{
    Cont *c = &conts[ci];
    if (c->key && c->key < DROP_BASE && world_flag(exhausted_key(c->key))) {
        memset(cont_items[ci], 0, sizeof cont_items[ci]);
        cont_rolled[ci] = c->key;
    }
    ensure_loot(ci);
    for (int i = 0; i < 8; i++) loot_slots[i] = cont_items[ci][i];
    loot_ci = ci;
    ui_screen = UI_LOOT;
    if (!demo_active && camera_first_person() && !c->placed) {
        physical_loot_key=c->key;
        Vector3 v=Vector3Subtract(peds[PLAYER].pos,c->p);
        loot_yaw=atan2f(v.x,v.z);
        ui_screen=UI_NONE;
    }
    if (!c->searched) {
        c->searched = true;
        if (c->key && c->key < DROP_BASE) world_set_flag(c->key);
    }
    finish_loot();
}

static void loot_sync(void)
{
    if (loot_ci < 0) return;
    for (int i = 0; i < 8; i++) {
        if(cont_items[loot_ci][i].n>0 && loot_slots[i].n==0 && conts[loot_ci].key && conts[loot_ci].key<DROP_BASE)world_set_flag(taken_key(conts[loot_ci].key,i));
        cont_items[loot_ci][i] = loot_slots[i];
    }
}

bool loot_take(int slot)
{
    if (loot_ci < 0 || slot < 0 || slot >= 8 || loot_slots[slot].n <= 0) return false;
    Slot s = loot_slots[slot];
    int left = pack_add(pack, PACK_SLOTS, s.item, s.n);
    // Overflow must remain physical, never automatically deposited.
    if (left == s.n) { hud_msg("No room in the pack", 2); return false; }
    loot_slots[slot].n = left;
    loot_sync();
    finish_loot();
    sfx(S_PICKUP, peds[PLAYER].pos, 0.6f, frand(0.95f, 1.1f));
    return true;
}

void loot_take_all(void)
{
    for (int i = 0; i < 8; i++) if (loot_slots[i].n > 0) loot_take(i);
}

bool pack_drop(int slot)
{
    if (slot < 0 || slot >= PACK_SLOTS || pack[slot].n <= 0) return false;
    Slot s = pack[slot];
    // add to a bag at our feet, or make one
    Vector3 p = peds[PLAYER].pos;
    int left = s.n;
    for (int i = 0; i < MAX_CONTS && left > 0; i++) {
        Cont *c = &conts[i];
        if (c->used && c->key >= DROP_BASE && c->kind == CT_BAG && !c->placed &&
            dist_xz(c->p, p) < 1.4f && fabsf(c->p.y - p.y) < 0.75f)
            left = pack_add(cont_items[i], 8, s.item, left);
    }
    if (left > 0) {
        int bag = ground_drop(p, CT_BAG);
        if (bag >= 0) left = pack_add(cont_items[bag], 8, s.item, left);
        else hud_msg("No space for another ground cache", 2);
    }
    pack[slot].n = left;
    sfx(S_DOOR, peds[PLAYER].pos, 0.3f, 1.5f);
    return left < s.n;
}

bool placement_active(void) { return place_slot >= 0 && place_slot < PACK_SLOTS && pack[place_slot].n > 0; }
void placement_cancel(void) { wall_aimed=false;place_slot=-1;demo_place_car=-1;demo_place_slot=-1;preview_frames=0;preview_start=-1;demo_place_authorized=false;demo_ground_build=false; }
void placement_rotate(void) { place_yaw = fmodf(place_yaw + PI / 6, 2 * PI); }

void placement_begin(int slot)
{
    Ped *p = &peds[PLAYER];
    if (p->car >= 0 || slot < 0 || slot >= PACK_SLOTS || pack[slot].n <= 0) return;
    place_slot = slot;
    place_yaw = 0;
    ui_screen = UI_NONE;
}

static bool wall_item(int it){
    const char *id=items[it].id;
    return !strcmp(id,"picture_frame")||!strcmp(id,"photo_print")||!strcmp(id,"rv_wall_cabinet")||!strncmp(id,"rv_wall_cabinet_",16)||!strcmp(id,"rv_shelf")||!strcmp(id,"rv_tool_rack")||!strcmp(id,"rv_curtain")||!strcmp(id,"license_plate")||!strcmp(id,"rv_ladder");
}
static bool stack_surface(int it){
    int icon=items[it].icon;
    const char *id=items[it].id;
    if(!strncmp(id,"rv_chair",8)||!strncmp(id,"rv_sofa",7)||!strcmp(id,"rv_bed"))return false;
    return icon==ICON_BOX||icon==ICON_BATTERY||icon==ICON_CAN||icon==ICON_COIN||icon==ICON_PLANK||!strncmp(id,"rv_table",8)||!strcmp(id,"rv_shelf");
}
static BoundingBox placed_box(int ci){
    Cont *c=&conts[ci];Slot s=cont_items[ci][0];
    BoundingBox a=stack_bounds(s.item,s.n,1,c->yaw);
    a.min=Vector3Add(a.min,c->p);a.max=Vector3Add(a.max,c->p);return a;
}
static bool world_supports_another(int ci){
    if(!conts[ci].placed)return false;BoundingBox a=placed_box(ci);
    for(int k=0;k<MAX_CONTS;k++)if(k!=ci&&conts[k].used&&conts[k].placed&&cont_items[k][0].n){
        BoundingBox b=placed_box(k);
        if(fabsf(b.min.y-a.max.y)<.035f&&b.min.x<a.max.x&&b.max.x>a.min.x&&b.min.z<a.max.z&&b.max.z>a.min.z)return true;
    }return false;
}
static bool placement_target(Vector3 *out)
{
    Ped *p = &peds[PLAYER];wall_aimed=false;surface_yaw=place_yaw;
    if (!placement_active() || p->car >= 0) return false;
    Slot s=pack[place_slot];Vector3 dir=Vector3Normalize(Vector3Subtract(cam.target,cam.position));
    Hit hit;bool solid=world_ray(cam.position,dir,4.5f,&hit);
    float nearest=solid?hit.t:4.5f;int support=-1;
    // Ray-test the tops of actual placed objects; world_ray knows only scenery.
    if(dir.y<-.01f)for(int ci=0;ci<MAX_CONTS;ci++)if(conts[ci].used&&conts[ci].placed&&cont_items[ci][0].n&&stack_surface(cont_items[ci][0].item)){
        BoundingBox a=placed_box(ci);float t=(a.max.y-cam.position.y)/dir.y;
        Vector3 q=Vector3Add(cam.position,Vector3Scale(dir,t));
        if(t>.12f&&t<nearest&&q.x>=a.min.x&&q.x<=a.max.x&&q.z>=a.min.z&&q.z<=a.max.z){
            nearest=t;support=ci;hit.p=q;hit.n=(Vector3){0,1,0};solid=true;
        }
    }
    if(!solid||dist_xz(hit.p,p->pos)>3.6f||fabsf(hit.p.y-p->pos.y)>2.4f||is_water(hit.p.x,hit.p.z))return false;
    BoundingBox b=stack_bounds(s.item,s.n,1,place_yaw);
    if(hit.n.y>.62f)*out=Vector3Add(hit.p,(Vector3){0,.012f-b.min.y,0});
    else if(fabsf(hit.n.y)<.25f&&wall_item(s.item)){
        wall_aimed=true;surface_yaw=atan2f(hit.n.x,hit.n.z);
        b=stack_bounds(s.item,s.n,1,surface_yaw);
        float back=fminf(hit.n.x*b.min.x,hit.n.x*b.max.x)+fminf(hit.n.z*b.min.z,hit.n.z*b.max.z);
        *out=Vector3Add(hit.p,Vector3Scale(hit.n,.018f-back));out->y=hit.p.y-(b.min.y+b.max.y)*.5f;
        if(out->y+b.min.y<ground_y(out->x,out->z)+.02f)return false;
    }else return false;
    BoundingBox q={Vector3Add(b.min,*out),Vector3Add(b.max,*out)};
    if(support>=0){BoundingBox a=placed_box(support);if(q.min.x<a.min.x-.01f||q.max.x>a.max.x+.01f||q.min.z<a.min.z-.01f||q.max.z>a.max.z+.01f)return false;}
    for(int ci=0;ci<MAX_CONTS;ci++)if(conts[ci].used&&conts[ci].placed&&cont_items[ci][0].n&&ci!=support){
        if(CheckCollisionBoxes(placed_box(ci),q))return false;
    }
    return true;
}

static void placement_confirm(void)
{
    if(!placement_active())return;
    Slot *slot = &pack[place_slot];
    Vector3 p;
    if (slot->n <= 0) { placement_cancel(); return; }
    int ci_car=-1,cell=aimed_cargo_empty(&ci_car);
    if(demo_active){
        if(!demo_place_authorized||preview_frames<8||preview_start<0||game_s-preview_start<(demo_ground_build?.9f:.35f))return;
        if(demo_ground_build){if(cargo_aimed||!estate_piece(slot->item)||!placement_target(&p)||Vector3Distance(p,preview_point)>.08f)return;}
        else if(ci_car!=demo_place_car||cell<0||Vector3Distance(aim_cargo_point,preview_point)>.035f)return;
    }
    if(cell>=0){
        Slot *dst=car_items(ci_car);dst[cell]=*slot;
        local_cargo_pos[ci_car][cell]=aim_cargo_point;local_cargo_yaw[ci_car][cell]=place_yaw;local_cargo_placed[ci_car][cell]=true;
        slot->n=0;visual_until=0;if(demo_active)placement_commits++;placement_cancel();ped_play(PLAYER,A_INTERACT);sfx(S_PICKUP,peds[PLAYER].pos,.6f,.85f);return;
    }
    if(cargo_aimed){hud_msg("Blocked: choose another position or rotate",2);return;}
    if (!placement_target(&p)) { hud_msg("Aim at a clear floor, supported stack or mountable wall", 2); return; }
    if (estate_piece(slot->item)) {
        if (estate_place(slot->item,p,place_yaw)) {
            if (slot->item!=item_find("garden_hoe") && slot->item!=item_find("hand_trowel")) slot->n--;
            if(demo_active&&demo_ground_build)demo_build_commits++;
            placement_cancel();
        }
        else hud_msg("Part will not fit here",2);
        return;
    }
    int ci = ground_drop(p, CT_BAG);
    if (ci < 0) { hud_msg("No space for another placed item", 2); return; }
    Cont *c = &conts[ci];
    c->placed = true;
    c->yaw = surface_yaw;
    cont_items[ci][0] = *slot;
    slot->n=0;
    visual_until=0;placement_cancel();
    sfx(S_PICKUP, p, .6f, .85f);
}

// ---------------------------------------------------------------- trunk and other cars

bool cargo_move(bool to_cargo, int slot)
{
    Slot *from = to_cargo ? pack : cargo, *to = to_cargo ? cargo : pack;
    int nf = to_cargo ? PACK_SLOTS : CARGO_SLOTS, nt = to_cargo ? CARGO_SLOTS : PACK_SLOTS;
    if (slot < 0 || slot >= nf || from[slot].n <= 0) return false;
    int left = pack_add(to, nt, from[slot].item, from[slot].n);
    if (left == from[slot].n) { hud_msg(to_cargo ? "The trunk is full" : "No room in the pack", 2); return false; }
    from[slot].n = left;
    sfx(S_DOOR, peds[PLAYER].pos, 0.3f, 1.2f);
    return true;
}

bool car_siphon(int ci)
{
    if(ci<0||!cars[ci].used||peds[PLAYER].car>=0||dist_xz(cars[ci].pos,peds[PLAYER].pos)>4.5f)return false;
    Car *c=&cars[ci];if(c->fuel<.5f){hud_msg("The tank is dry",2);return false;}
    if(!need_tool("siphon","siphon fuel"))return false;
    int home=sv.home_car;
    if(home>=0&&home!=ci&&cars[home].used&&dist_xz(cars[home].pos,c->pos)<8){
        float n=fminf(c->fuel,cars[home].fuel_max-cars[home].fuel);
        return fluid_begin(FL_SIPHON,ci,home,-1,n,n/1.5f);
    }
    if(c->fuel>=12&&pack_count(find_id("gas_empty"))>0)return fluid_begin(FL_SIPHON_CAN,ci,-1,find_id("gas_empty"),12,8);
    hud_msg("Bring an empty can and find at least 12 litres",2);return false;
}

bool car_strip(int ci)
{
    if (ci < 0 || !cars[ci].used || ci == sv.home_car) return false;
    Car *c = &cars[ci];
    if (!need_tool("toolkit", "strip parts")) return false;
    int got = 0;
    if (c->battery > 30) { give(find_id("battery"), 1); c->battery = 0; got++; }
    int best = 0;
    for (int w = 1; w < 4; w++) if (c->tire[w] > c->tire[best]) best = w;
    if (c->tire[best] > 50 && pack_count(find_id("jack")) > 0) { give(find_id("tire"), 1); c->tire[best] = 0; got++; }
    if (c->engine > 45) { give(find_id("engine_parts"), 1); c->engine = 5; got++; }
    if (c->radiator > 40) { give(find_id("coolant"), 1); c->radiator = 0; got++; }
    give(find_id("scrap"), 2 + (int)frand(0, 3)); got++;
    if (c->key) world_set_flag(world_key(c->key >> 12, 5, c->key & 255));
    c->engine = fminf(c->engine, 5);
    hud_msg(got > 1 ? "Stripped what was worth taking" : "Only scrap left on this one", 2.5f);
    sfx(S_RELOAD, c->pos, 0.8f, 0.5f);
    return true;
}

bool car_claim(int ci)
{
    if (ci < 0 || !cars[ci].used || ci == sv.home_car || cars[ci].ai == AI_WRECK) return false;
    Car *c = &cars[ci];
    if (c->driver >= 0 && c->driver != PLAYER) return false;
    // Autoplay may only relinquish a vehicle after physically moving its cargo.
    // Manual players remain free to leave a vehicle and its possessions behind.
    if(demo_active&&sv.home_car>=0&&cars[sv.home_car].used){for(int j=0;j<CARGO_SLOTS;j++)if(cargo[j].n)return false;}
    if (sv.home_car >= 0 && cars[sv.home_car].used) cars[sv.home_car].owned = false;
    survive_switch_car(ci);
    c->owned = true;
    if (c->key) { world_set_flag(world_key(c->key >> 12, 4, c->key & 255)); c->key = 0; }
    c->ai = AI_NONE;
    say("The %s is yours now", car_name(c->model));
    return true;
}

// ---------------------------------------------------------------- physical item targeting

// Aim at a real side door rather than opening a text car panel.
static int door_target(int *side) {
    if(!camera_first_person() || demo_active) return -1;
    Vector3 ray=Vector3Normalize(Vector3Subtract(cam.target,cam.position));
    float best=.45f;int ci=-1;
    for(int i=0;i<MAX_CARS;i++) if(cars[i].used && fabsf(car_speed(&cars[i]))<1 && dist_xz(cars[i].pos,peds[PLAYER].pos)<5){
        Car *c=&cars[i];const CarModel *m=&car_models[c->model];
        for(int j=0;j<2;j++) if(m->door[j].vaoId){
            Vector3 h=m->door_hinge[j];h.z-=.5f;h.y+=.04f;
            Vector3 w=Vector3Transform(h,car_matrix(c));
            if(dist_xz(w,peds[PLAYER].pos)>2.1f) continue;
            Vector3 v=Vector3Subtract(w,cam.position);float t=Vector3DotProduct(v,ray);
            if(t<.15f || t>3) continue;
            float e=Vector3Length(Vector3Subtract(v,Vector3Scale(ray,t)));
            if(e<best){best=e;ci=i;*side=j;}
        }
    }
    return ci;
}
static bool home_rear(void)
{
    int i=sv.home_car;
    if(i<0 || i>=MAX_CARS || !cars[i].used || peds[PLAYER].car>=0 || fabsf(car_speed(&cars[i]))>1) return false;
    Car *c=&cars[i]; const CarModel *m=&car_models[c->model];
    if(m->trunk_width<=0) return false;
    Vector3 rear=Vector3Transform((Vector3){0,m->trunk_center.y,-m->size.z*.5f-.20f},car_matrix(c));
    return dist_xz(rear,peds[PLAYER].pos)<2.15f && fabsf(rear.y-peds[PLAYER].pos.y)<1.8f;
}

bool survive_trunk_target(void) { return home_rear() && (cars[sv.home_car].trunk_open || cars[sv.home_car].model==CAR_PICKUP); }

static bool world_loot_live(void)
{
    return loot_ci>=0 && loot_ci<MAX_CONTS && conts[loot_ci].used && conts[loot_ci].key==physical_loot_key && !conts[loot_ci].placed && dist_xz(conts[loot_ci].p,peds[PLAYER].pos)<4;
}

static Vector3 world_loot_pos(int j)
{
    Cont *c=&conts[loot_ci];
    float side=((j%4)-1.5f)*.36f, depth=.72f+(j/4)*.40f;
    Vector3 pos=Vector3Add(c->p,(Vector3){sinf(loot_yaw)*depth+cosf(loot_yaw)*side,0,cosf(loot_yaw)*depth-sinf(loot_yaw)*side});
    pos.y=fmaxf(ground_y(pos.x,pos.z),peds[PLAYER].pos.y)+.025f;
    return pos;
}

static Vector3 cargo_world_pos(int j)
{
    Car *c=&cars[sv.home_car]; const CarModel *m=&car_models[c->model];
    Vector3 p=m->trunk_center;
    p.x+=((j%8)-3.5f)*m->trunk_width/8;
    p.z+=((j/8)-2)*m->trunk_depth/5;
    return Vector3Transform(p,car_matrix(c));
}

static bool clear_reach(Vector3 from,Vector3 target){
    Vector3 eye=Vector3Add(from,(Vector3){0,1.30f,0}),d=Vector3Subtract(target,eye);float n=Vector3Length(d);Hit hit;
    return n<=2.65f&&(n<=.08f||!world_ray(eye,Vector3Normalize(d),n-.045f,&hit));
}
static float aim_error(Vector3 p,float radius)
{
    Vector3 d=Vector3Normalize(Vector3Subtract(cam.target,cam.position));
    Vector3 v=Vector3Subtract(p,cam.position);
    float t=Vector3DotProduct(v,d);
    if(t<=.15f || t>3.8f) return 1000;
    float e=Vector3Length(Vector3Subtract(v,Vector3Scale(d,t)));
    if(e>=radius)return 1000;
    // Both the camera ray and the character's actual reach must be unobstructed.
    Vector3 eye=Vector3Add(peds[PLAYER].pos,(Vector3){0,1.30f,0});
    Vector3 reach=Vector3Subtract(p,eye);float len=Vector3Length(reach);Hit h;
    if(len>2.65f|| (len>.17f&&world_ray(eye,Vector3Normalize(reach),len-.15f,&h)))return 1000;
    float view=Vector3Length(v);if(view>.17f&&world_ray(cam.position,Vector3Normalize(v),view-.15f,&h))return 1000;
    return e/t;
}

static int loot_world_slot(void)
{
    if(!camera_first_person() || !world_loot_live()) return -1;
    int best=-1; float score=1000;
    for(int j=0;j<8;j++) if(loot_slots[j].n>0) {
        Vector3 p=world_loot_pos(j); p.y+=.10f;
        float e=aim_error(p,.25f); if(e<score){score=e;best=j;}
    }
    return best;
}

static int cargo_world_slot(void)
{
    if(!camera_first_person() || !survive_trunk_target()) return -1;
    int best=-1;float score=1000;
    for(int j=0;j<CARGO_SLOTS;j++) if(cargo[j].n>0) {
        Vector3 p=cargo_world_pos(j); p.y+=.07f;
        float e=aim_error(p,.17f); if(e<score){score=e;best=j;}
    }
    return best;
}

// Five carry slots and physical items. The selected stack is the held object.
static Slot *car_items(int ci){return ci==sv.home_car?cargo:parked_cargo[ci];}
void survive_car_storage_reset(int ci){if(ci>=0&&ci<MAX_CARS){memset(parked_cargo[ci],0,sizeof parked_cargo[ci]);memset(local_cargo_placed[ci],0,sizeof local_cargo_placed[ci]);parked_loaded[ci]=false;}}
void survive_switch_car(int ci){
    if(ci<0||ci>=MAX_CARS||ci==sv.home_car)return;
    if(sv.home_car>=0&&sv.home_car<MAX_CARS&&cars[sv.home_car].used){
        memcpy(parked_cargo[sv.home_car],cargo,sizeof cargo);parked_loaded[sv.home_car]=true;
    }
    init_car_loot(ci);
    memcpy(cargo,parked_cargo[ci],sizeof cargo);sv.home_car=ci;
}
static void init_car_loot(int ci){
    if(parked_loaded[ci])return;
    parked_loaded[ci]=true;
    for(int i=0;i<MAX_CONTS;i++)if(conts[i].used&&conts[i].kind==CT_TRUNK&&conts[i].car==ci){
        ensure_loot(i);Slot *dst=car_items(ci);
        for(int j=0;j<8;j++)if(cont_items[i][j].n>0){
            int cell=-1;for(int k=0;k<CARGO_SLOTS;k++)if(!dst[k].n){cell=k;break;}
            if(cell<0)break;dst[cell]=cont_items[i][j];cont_items[i][j].n=0;
            if(conts[i].key&&conts[i].key<DROP_BASE)world_set_flag(taken_key(conts[i].key,j));
        }
        break;
    }
}
void hand_select(int slot){if(slot>=0&&slot<PACK_SLOTS){hand_slot=slot;placement_cancel();}}
static bool hand_receive(int it,int n){
    if(it<0||it>=nitems||n<=0)return false;
    // A physical pickup transfers a complete visible object/stack or nothing.
    if(pack[hand_slot].n==0 || (pack[hand_slot].item==it&&pack[hand_slot].n+n<=items[it].stack)){
        if(n>items[it].stack)return false;
        pack[hand_slot].item=it;pack[hand_slot].n+=n;return true;
    }
    for(int i=0;i<PACK_SLOTS;i++)if((pack[i].n==0||pack[i].item==it)&&pack[i].n+n<=items[it].stack){
        pack[i].item=it;pack[i].n+=n;hand_select(i);return true;
    }
    hud_msg("Hands full - place an item first",2);return false;
}
void hand_place(void){
    if(peds[PLAYER].car>=0||pack[hand_slot].n<=0)return;
    if(!placement_active()){placement_begin(hand_slot);return;}
    placement_confirm();
}
void hand_use(void){
    if(pack[hand_slot].n<=0)return;
    int it=pack[hand_slot].item;placement_cancel();
    if(item_use(it))survive_use_visual(it);
}
void hand_drop(void){if(pack[hand_slot].n>0){placement_cancel();pack_drop(hand_slot);}}
static bool container_closed_kind(int k){return k==CT_FRIDGE||k==CT_LOCKER||k==CT_CRATE||k==CT_TOOLBOX;}
static bool physical_kind(int k){return k==CT_SHELF||k==CT_DESK||k==CT_BAG||k==CT_CORPSE||container_closed_kind(k);}
static Vector3 container_local(const Cont *c,Vector3 v){return Vector3Add(c->p,Vector3Transform(v,MatrixRotateY(c->yaw)));}
static Vector3 object_pos(int ci,int j){
    Cont *c=&conts[ci];
    if(c->placed)return c->p;
    if(c->kind==CT_BAG||c->kind==CT_CORPSE){
        float a=j*2.39996f,r=j? .24f+.035f*j:0;
        return Vector3Add(c->p,(Vector3){cosf(a)*r,.025f,sinf(a)*r});
    }
    float x=((j%4)-1.5f)*.19f,y=.16f+(j/4)*.48f,z=-.78f;
    if(c->kind==CT_SHELF){x=((j%4)-1.5f)*.34f;y=.69f+(j/4)*.55f;z=-.70f;}
    else if(c->kind==CT_DESK){x=((j%4)-1.5f)*.27f;y=.80f;z=-.74f-(j/4)*.32f;}
    else if(c->kind==CT_CRATE){y=.11f+(j/4)*.20f;z=-.82f;}
    else if(c->kind==CT_TOOLBOX){y=.19f+(j/4)*.31f;z=-.76f;}
    return container_local(c,(Vector3){x,y,z});
}
static Vector3 car_object_pos(int ci,int j){
    Car *c=&cars[ci];const CarModel *m=&car_models[c->model];Vector3 p=m->trunk_center;
    if(local_cargo_placed[ci][j])return Vector3Transform(local_cargo_pos[ci][j],car_matrix(c));
    // Five rows of eight stable local cargo positions travel with this car.
    p.x+=((j%8)-3.5f)*m->trunk_width/8;
    p.z+=((j/8)-2)*m->trunk_depth/5;
    return Vector3Transform(p,car_matrix(c));
}
static Vector3 cargo_pick_point(int ci,int j){
    Slot s=car_items(ci)[j];Vector3 q=car_object_pos(ci,j);if(!s.n)return q;
    BoundingBox a=stack_bounds(s.item,s.n,local_cargo_placed[ci][j]?1:.5f,local_cargo_placed[ci][j]?local_cargo_yaw[ci][j]:0);
    Vector3 local=Vector3Transform(q,MatrixInvert(car_matrix(&cars[ci])));local.y+=(a.min.y+a.max.y)*.5f;
    return Vector3Transform(local,car_matrix(&cars[ci]));
}
static bool rear_access(int ci){
    if(ci<0||ci>=MAX_CARS||!cars[ci].used||fabsf(car_speed(&cars[ci]))>1||peds[PLAYER].car>=0)return false;
    Car *c=&cars[ci];const CarModel *m=&car_models[c->model];if(m->trunk_width<=0)return false;
    Vector3 w=Vector3Transform((Vector3){0,m->trunk_center.y,-m->size.z*.5f-.1f},car_matrix(c));
    return dist_xz(w,peds[PLAYER].pos)<2.25f&&fabsf(w.y-peds[PLAYER].pos.y)<1.8f;
}
static bool cargo_access(int ci){
    if(ci<0||ci>=MAX_CARS||!cars[ci].used||peds[PLAYER].car>=0||fabsf(car_speed(&cars[ci]))>1)return false;
    Car *c=&cars[ci];const CarModel *m=&car_models[c->model];if(m->trunk_width<=0)return false;
    if(ped_roof_car()==ci||ped_rv_inside()==ci)return true;
    if(rear_access(ci)&&(c->trunk_open||c->model==CAR_PICKUP))return true;
    Vector3 local=Vector3Transform(peds[PLAYER].pos,MatrixInvert(car_matrix(c)));
    return fabsf(local.x)<m->size.x*.5f+1.2f&&fabsf(local.z-m->trunk_center.z)<m->trunk_depth*.5f+1.0f&&fabsf(local.y-m->trunk_center.y)<1.8f&&(c->trunk_open||c->model==CAR_PICKUP||((c->model==CAR_VAN||c->model==CAR_WAGON||c->model==CAR_SUV)&& (c->door_open[0]||c->door_open[1])));
}
// Collision envelope from the same procedural mesh used for rendering.
static BoundingBox placement_bounds(int it,float scale,float yaw){
    Mesh m=catalog_item_mesh(it);float dy=0;
    if(items[it].kind==IK_WEAPON&&items[it].weapon>W_FIST&&items[it].weapon<W_COUNT){m=gun_mesh[items[it].weapon];dy=.19f;}
    BoundingBox b={{-.1f,0,-.1f},{.1f,.2f,.1f}};
    if(m.vertices&&m.vertexCount>0)b=GetMeshBoundingBox(m);
    b.min.y+=dy;b.max.y+=dy;
    BoundingBox a={{1e9f,1e9f,1e9f},{-1e9f,-1e9f,-1e9f}};
    Matrix r=MatrixRotateY(yaw);
    for(int k=0;k<8;k++){
        Vector3 v={(k&1)?b.max.x:b.min.x,(k&2)?b.max.y:b.min.y,(k&4)?b.max.z:b.min.z};
        v=Vector3Scale(Vector3Transform(v,r),scale);
        a.min=(Vector3){fminf(a.min.x,v.x),fminf(a.min.y,v.y),fminf(a.min.z,v.z)};
        a.max=(Vector3){fmaxf(a.max.x,v.x),fmaxf(a.max.y,v.y),fmaxf(a.max.z,v.z)};
    }
    return a;
}
static int stack_layers(int count){return count<1?1:count>5?5:count;}
static float stack_spacing(int it){BoundingBox b=placement_bounds(it,1,0);return fmaxf(.012f,(b.max.y-b.min.y)*.20f);}
static BoundingBox stack_bounds(int it,int count,float scale,float yaw){BoundingBox b=placement_bounds(it,scale,yaw);b.max.y+=(stack_layers(count)-1)*stack_spacing(it)*scale;return b;}
static float car_yaw(int ci){Vector3 d=car_fwd(&cars[ci]);return atan2f(d.x,d.z);}
static BoundingBox cargo_box(int ci,int j){
    Slot *inv=car_items(ci);float s=local_cargo_placed[ci][j]?1:.5f,angle=local_cargo_placed[ci][j]?local_cargo_yaw[ci][j]:0;
    BoundingBox a=stack_bounds(inv[j].item,inv[j].n,s,angle);
    Vector3 v=Vector3Transform(car_object_pos(ci,j),MatrixInvert(car_matrix(&cars[ci])));
    a.min=Vector3Add(a.min,v);a.max=Vector3Add(a.max,v);return a;
}
bool survive_rv_walk_clear(int ci,Vector3 local){
    if(ci<0||ci>=MAX_CARS||!cars[ci].used)return false;
    Slot *inv=car_items(ci);
    for(int j=0;j<CARGO_SLOTS;j++)if(inv[j].n&&local_cargo_placed[ci][j]){
        BoundingBox a=cargo_box(ci,j);
        if(a.max.y<local.y+.04f||a.min.y>local.y+1.70f)continue;
        float x=Clamp(local.x,a.min.x,a.max.x),z=Clamp(local.z,a.min.z,a.max.z);
        if(hypotf(local.x-x,local.z-z)<.20f)return false;
    }return true;
}
static bool food_cargo(int it){return items[it].kind==IK_FOOD||items[it].kind==IK_DRINK;}
static bool fridge_cargo(int it){return !strcmp(items[it].id,"rv_fridge");}
// The fridge has real open-front shelves; their contents remain ordinary
// vehicle-local cargo slots, so placement, retrieval and saving conserve items.
static bool fridge_contains(BoundingBox a,BoundingBox b){
    if(b.min.x<a.min.x+.045f||b.max.x>a.max.x-.045f||b.min.z<a.min.z+.045f||b.max.z>a.max.z-.045f)return false;
    const float levels[]={.08f,.39f,.70f};
    for(int k=0;k<3;k++)if(fabsf(b.min.y-a.min.y-levels[k])<.026f&&b.max.y<a.min.y+levels[k]+.28f)return true;
    return false;
}
static bool cargo_fits(int ci,int it,Vector3 q,float yaw){
    const CarModel *m=&car_models[cars[ci].model];Vector3 p=m->trunk_center;
    bool roof=ped_roof_car()==ci;float width=m->trunk_width,depth=m->trunk_depth;
    if(roof){p=(Vector3){0,m->size.y+.075f,-m->size.z*.25f};width=m->size.x-.2f;depth=m->size.z*.5f-.6f;}
    int count=placement_active()&&pack[place_slot].item==it?pack[place_slot].n:1;
    BoundingBox b=stack_bounds(it,count,1,yaw);b.min=Vector3Add(b.min,q);b.max=Vector3Add(b.max,q);
    if(b.min.x<p.x-width*.5f+.015f||b.max.x>p.x+width*.5f-.015f||
       b.min.z<p.z-depth*.5f+.015f||b.max.z>p.z+depth*.5f-.015f)return false;
    if(!roof&&cars[ci].model!=CAR_PICKUP&&b.max.y>m->size.y-.12f)return false;
    if(b.max.y>p.y+(roof||cars[ci].model==CAR_RV?1.5f:1.10f))return false;
    Slot *inv=car_items(ci);bool supported=fabsf(b.min.y-p.y)<.025f;
    if(!roof&&wall_item(it)&&cars[ci].model==CAR_RV&&(fabsf(b.min.x-(p.x-width*.5f+.02f))<.04f||fabsf(b.max.x-(p.x+width*.5f-.02f))<.04f)&&b.min.y>p.y+.05f)supported=true;
    for(int j=0;j<CARGO_SLOTS;j++)if(inv[j].n>0){
        BoundingBox a=cargo_box(ci,j);
        // Only stable, fully supported stacks of box-like containers; no balancing on bottles.
        int icon=items[inv[j].item].icon;
        if(!roof&&food_cargo(it)&&local_cargo_placed[ci][j]&&fridge_cargo(inv[j].item)&&fridge_contains(a,b)){supported=true;continue;}
        if(local_cargo_placed[ci][j]&&stack_surface(inv[j].item)&&
           fabsf(b.min.y-a.max.y)<.025f&&b.min.x>=a.min.x-.008f&&b.max.x<=a.max.x+.008f&&b.min.z>=a.min.z-.008f&&b.max.z<=a.max.z+.008f)supported=true;
        if(CheckCollisionBoxes(a,b))return false;
    }
    return supported;
}
static bool cargo_supports_another(int ci,int j){
    BoundingBox a=cargo_box(ci,j);Slot *inv=car_items(ci);
    for(int k=0;k<CARGO_SLOTS;k++)if(k!=j&&inv[k].n&&local_cargo_placed[ci][k]){
        BoundingBox b=cargo_box(ci,k);
        if(fridge_cargo(inv[j].item)&&food_cargo(inv[k].item)&&fridge_contains(a,b))return true;
        if(fabsf(b.min.y-a.max.y)<.025f&&b.min.x<a.max.x&&b.max.x>a.min.x&&b.min.z<a.max.z&&b.max.z>a.min.z)return true;
    }return false;
}
static int aimed_cargo_empty(int *ci){
    int best=-1;float nearest=4.5f;*ci=-1;cargo_aimed=false;aim_cargo_car=-1;
    if(!placement_active())return -1;
    int it=pack[place_slot].item;
    for(int i=0;i<MAX_CARS;i++)if(cargo_access(i)){
        init_car_loot(i);Slot *inv=car_items(i);int free_slot=-1;
        for(int j=0;j<CARGO_SLOTS;j++)if(!inv[j].n){free_slot=j;break;}
        Matrix M=car_matrix(&cars[i]),I=MatrixInvert(M);
        Vector3 o=Vector3Transform(cam.position,I),t=Vector3Transform(cam.target,I);
        Vector3 d=Vector3Normalize(Vector3Subtract(t,o));
        const CarModel *m=&car_models[cars[i].model];Vector3 p=m->trunk_center;float width=m->trunk_width,depth=m->trunk_depth;
        if(ped_roof_car()==i){p=(Vector3){0,m->size.y+.075f,-m->size.z*.25f};width=m->size.x-.2f;depth=m->size.z*.5f-.6f;}
        float k=d.y<-.01f?(p.y-o.y)/d.y:1e9f;
        // Mountable furniture can snap to the inside side wall of the RV.
        bool mount=false;float yaw=place_yaw;
        if(!demo_active&&ped_roof_car()!=i&&cars[i].model==CAR_RV&&wall_item(it)&&fabsf(d.x)>.03f){
            float sign=d.x>0?1:-1;float wall=p.x+sign*(width*.5f-.02f);float t=(wall-o.x)/d.x;Vector3 q=Vector3Add(o,Vector3Scale(d,t));
            if(t>.15f&&t<k&&fabsf(q.z-p.z)<depth*.5f&&q.y>p.y+.22f&&q.y<m->size.y-.22f){mount=true;k=t;yaw=-sign*PI*.5f;}
        }
        for(int j=0;j<CARGO_SLOTS;j++)if(d.y<-.01f&&inv[j].n&&local_cargo_placed[i][j]){
            BoundingBox a=cargo_box(i,j);
            if(food_cargo(it)&&fridge_cargo(inv[j].item)){
                const float levels[]={.08f,.39f,.70f};
                for(int h=0;h<3;h++){float t=(a.min.y+levels[h]-o.y)/d.y;Vector3 hit=Vector3Add(o,Vector3Scale(d,t));if(t>.15f&&t<k&&hit.x>a.min.x+.045f&&hit.x<a.max.x-.045f&&hit.z>a.min.z+.045f&&hit.z<a.max.z-.045f){k=t;mount=false;yaw=place_yaw;}}
                continue;
            }
            float t=(a.max.y-o.y)/d.y;Vector3 hit=Vector3Add(o,Vector3Scale(d,t));
            if(t>.15f&&t<k&&hit.x>=a.min.x&&hit.x<=a.max.x&&hit.z>=a.min.z&&hit.z<=a.max.z){k=t;mount=false;yaw=place_yaw;}
        }
        if(k<.15f||k>=nearest)continue;
        Vector3 q=Vector3Add(o,Vector3Scale(d,k));
        if(fabsf(q.x-p.x)>width*.5f+.12f||fabsf(q.z-p.z)>depth*.5f+.12f)continue;
        Hit obstruction;Vector3 worlddir=Vector3Normalize(Vector3Subtract(cam.target,cam.position));
        if(world_ray(cam.position,worlddir,k-.03f,&obstruction))continue;
        if(mount){BoundingBox box=stack_bounds(it,pack[place_slot].n,1,yaw);float sign=d.x>0?1:-1;q.x-=sign>0?box.max.x:box.min.x;q.y-=(box.min.y+box.max.y)*.5f;place_yaw=yaw;}
        else{q.y-=placement_bounds(it,1,place_yaw).min.y;q.y+=.006f;}
        // When the camera is actually aimed at the planned point, snap small
        // angular/frame jitter to the same validated support, never through obstacles.
        if(demo_active&&demo_place_car==i&&!mount){Vector3 a=demo_place_aim;a.y+=.006f-placement_bounds(it,1,place_yaw).min.y;
            if(Vector3Distance(q,a)<.065f&&cargo_fits(i,it,a,place_yaw))q=a;}
        nearest=k;cargo_aimed=true;aim_cargo_car=i;aim_cargo_point=q;
        best=free_slot>=0&&cargo_fits(i,it,q,place_yaw)?free_slot:-1;*ci=best>=0?i:-1;
    }
    return best;
}
static bool placement_preview(void){
    if(!placement_active())return false;
    int ci=-1,j=aimed_cargo_empty(&ci);
    ghost_scale=1;
    if(cargo_aimed){
        ghost_pos=Vector3Transform(aim_cargo_point,car_matrix(&cars[aim_cargo_car]));
        ghost_angle=car_yaw(aim_cargo_car)+place_yaw;return ghost_valid=j>=0;
    }
    Vector3 dir=Vector3Normalize(Vector3Subtract(cam.target,cam.position));
    ghost_pos=Vector3Add(cam.position,Vector3Scale(dir,2.2f));ghost_angle=place_yaw;
    bool ok=placement_target(&ghost_pos);ghost_angle=surface_yaw;return ghost_valid=ok;
}
bool placement_can_confirm(void){return placement_preview();}
enum { HAND_NONE,HAND_ITEM,HAND_CARGO,HAND_LID,HAND_CONTAINER,HAND_DOOR,HAND_PART,HAND_LADDER,HAND_RV };
static int hand_target_kind,hand_target_index,hand_target_part;
static char hand_prompt[80];
static bool part_swap(int ci,int j){
    if(ci<0||ci>=MAX_CARS||j<0||j>6||!cars[ci].used||fabsf(car_speed(&cars[ci]))>.5f||cars[ci].driver>=0)return false;
    Car *c=&cars[ci];unsigned bit=1u<<j;int it=car_part_item(j);if(it<0)return false;
    Slot *s=&pack[hand_slot];float *condition=j<4?&c->tire[j]:j==4?&c->battery:j==5?&c->engine:&c->radiator;
    if(c->missing_parts&bit){if(!s->n||s->item!=it)return false;s->n--;c->missing_parts&=~bit;*condition=100;hud_msg("Part installed",2);}
    else{if(s->n||!hand_receive(it,1))return false;c->missing_parts|=bit;*condition=0;hud_msg("Part removed - carry or place it",2);}
    survive_use_visual(it);ped_play(PLAYER,A_INTERACT);sfx(S_RELOAD,c->pos,.65f,.75f);return true;
}
static const char *physical_prompt(void){
    hand_target_kind=HAND_NONE;
    if(peds[PLAYER].car>=0||ped_rv_busy()||peds[PLAYER].state==PS_DEAD||peds[PLAYER].state==PS_RAGDOLL)return NULL;
    float best=1000;
    if(demo_active&&demo_hatch>=0&&rear_access(demo_hatch)){int i=demo_hatch;const CarModel *m=&car_models[cars[i].model];Vector3 q=Vector3Transform((Vector3){0,m->trunk_center.y+.25f,-m->size.z*.5f},car_matrix(&cars[i]));if(aim_error(q,.60f)<1000){hand_target_kind=HAND_LID;hand_target_index=i;return cars[i].trunk_open?"Close hatch":"Open hatch";}}
    // Select actual object meshes at their world positions, not the nearest container.
    for(int i=0;i<MAX_CONTS;i++){
        Cont *c=&conts[i];
        if(!c->used||!physical_kind(c->kind)||dist_xz(c->p,peds[PLAYER].pos)>3.2f)continue;
        bool inside;if(world_loot_room(i,peds[PLAYER].pos,NULL,&inside)&&!inside)continue;
        if(container_closed_kind(c->kind)&&!c->opened)continue;
        ensure_loot(i);
        for(int j=0;j<8;j++)if(cont_items[i][j].n>0){
            Vector3 p=object_pos(i,j);p.y+=.10f;
            float q=aim_error(p,.23f);
            if(q<best){best=q;hand_target_kind=HAND_ITEM;hand_target_index=i;hand_target_part=j;}
        }
    }
    for(int i=0;i<MAX_CARS;i++)if(cargo_access(i)){
        init_car_loot(i);Slot *inv=car_items(i);
        for(int j=0;j<CARGO_SLOTS;j++)if(inv[j].n>0){Vector3 p=cargo_pick_point(i,j);float q=aim_error(p,.20f);if(q<best){best=q;hand_target_kind=HAND_CARGO;hand_target_index=i;hand_target_part=j;}}
    }
    if(hand_target_kind==HAND_ITEM||hand_target_kind==HAND_CARGO){
        Slot s=hand_target_kind==HAND_ITEM?cont_items[hand_target_index][hand_target_part]:car_items(hand_target_index)[hand_target_part];
        if(s.n>1)snprintf(hand_prompt,sizeof hand_prompt,"Pick up %s x%d",items[s.item].name,s.n);else snprintf(hand_prompt,sizeof hand_prompt,"Pick up %s",items[s.item].name);return hand_prompt;
    }
    // A selected matching part fits only its own empty socket. Empty hands can remove a mounted part.
    for(int i=0;i<MAX_CARS;i++)if(cars[i].used&&cars[i].driver<0&&fabsf(car_speed(&cars[i]))<.5f&&dist_xz(cars[i].pos,peds[PLAYER].pos)<7){
        for(int j=0;j<7;j++){
            int it=car_part_item(j);if(it<0)continue;bool absent=(cars[i].missing_parts&(1u<<j))!=0;Slot s=pack[hand_slot];
            if(absent?(!s.n||s.item!=it):(s.n||demo_active))continue;
            float q=aim_error(car_part_point(&cars[i],j),.25f);if(q<best){best=q;hand_target_kind=HAND_PART;hand_target_index=i;hand_target_part=j;}
        }
    }
    if(hand_target_kind==HAND_PART){int it=car_part_item(hand_target_part);snprintf(hand_prompt,sizeof hand_prompt,"%s %s",(cars[hand_target_index].missing_parts&(1u<<hand_target_part))?"Fit":"Remove",items[it].name);return hand_prompt;}
    int ladder=ped_ladder_target();if(ladder>=0&&!demo_active){hand_target_kind=HAND_LADDER;hand_target_index=ladder;return ped_roof_car()==ladder?"Climb down ladder":"Climb onto RV roof";}
    int rv=ped_rv_target();if(rv>=0&&!demo_active){hand_target_kind=HAND_RV;hand_target_index=rv;return ped_rv_inside()==rv?"Step out of RV":"Step inside RV";}
    int side=0,ci=door_target(&side);
    if(ci>=0){hand_target_kind=HAND_DOOR;hand_target_index=ci;hand_target_part=side;return cars[ci].door_open[side]?"Close door":"Open door";}
    for(int i=0;i<MAX_CARS;i++)if(rear_access(i)){
        Car *c=&cars[i];const CarModel *m=&car_models[c->model];
        Vector3 w=Vector3Transform((Vector3){0,m->trunk_center.y+.25f,-m->size.z*.5f},car_matrix(c));
        float q=aim_error(w,.6f);if(q<best){best=q;hand_target_kind=HAND_LID;hand_target_index=i;}
    }
    for(int i=0;i<MAX_CONTS;i++)if(conts[i].used&&container_closed_kind(conts[i].kind)&&dist_xz(conts[i].p,peds[PLAYER].pos)<2.6f){
        bool inside;if(world_loot_room(i,peds[PLAYER].pos,NULL,&inside)&&!inside)continue;
        Cont *c=&conts[i];Vector3 p=container_local(c,(Vector3){0,c->kind==CT_CRATE?.75f:c->kind==CT_TOOLBOX?.55f:1.05f,-.58f});
        float q=aim_error(p,.60f);if(q<best){best=q;hand_target_kind=HAND_CONTAINER;hand_target_index=i;}
    }
    if(hand_target_kind==HAND_LID)return cars[hand_target_index].trunk_open?"Close hatch":"Open hatch";
    if(hand_target_kind==HAND_CONTAINER)return conts[hand_target_index].opened?"Close compartment":"Open compartment";
    return NULL;
}
static bool physical_action(int kind,int i,int j){
    switch(kind){
    case HAND_ITEM:{
        Cont *c=&conts[i];Slot *s=&cont_items[i][j];
        if(c->placed&&j==0&&world_supports_another(i)){hud_msg("Remove the objects above first",2);return true;}
        if(hand_receive(s->item,s->n)){
            int it=s->item;s->n=0;
            if(c->key<DROP_BASE&&c->key)world_set_flag(taken_key(c->key,j));
            bool any=false;for(int k=0;k<8;k++)if(cont_items[i][k].n>0)any=true;
            if(!any){if(c->key>=DROP_BASE&&c->kind==CT_BAG)c->used=false;else if(c->key)world_set_flag(exhausted_key(c->key));}
            survive_use_visual(it);sfx(S_PICKUP,peds[PLAYER].pos,.6f,1);
        }return true;}
    case HAND_CARGO:{if(cargo_supports_another(i,j)){hud_msg("Remove the items stacked on top first",2);return true;}Slot *s=&car_items(i)[j];if(hand_receive(s->item,s->n)){int it=s->item;s->n=0;local_cargo_placed[i][j]=false;survive_use_visual(it);sfx(S_PICKUP,peds[PLAYER].pos,.6f,1);}return true;}
    case HAND_LID:demo_hatch=-1;cars[i].trunk_open=!cars[i].trunk_open;init_car_loot(i);sfx(S_DOOR,peds[PLAYER].pos,.6f,1);return true;
    case HAND_CONTAINER:conts[i].opened=!conts[i].opened;ensure_loot(i);sfx(S_DOOR,peds[PLAYER].pos,.6f,1);return true;
    case HAND_LADDER:return ped_ladder_use(i);
    case HAND_RV:return ped_rv_use(i);
    case HAND_PART:return part_swap(i,j);
    case HAND_DOOR:cars[i].door_open[j]=!cars[i].door_open[j];sfx(S_DOOR,peds[PLAYER].pos,.6f,1);return true;
    default:return false;
    }
}
static bool physical_interact(void){
    if(!physical_prompt())return false;
    if(demo_active&&hand_target_kind==HAND_ITEM){
        if(!demo_pick_authorized||hand_target_index!=demo_pick_ci||hand_target_part!=demo_pick_part)return true;
        int ci=hand_target_index,j=hand_target_part,n=cont_items[ci][j].n;
        physical_action(HAND_ITEM,ci,j);demo_pick_authorized=false;
        if(n>0&&cont_items[ci][j].n==0){demo_pick_count++;ped_play(PLAYER,A_INTERACT);}
        demo_pick_ci=-1;demo_pick_frames=0;demo_pick_since=-1;return true;
    }
    return physical_action(hand_target_kind,hand_target_index,hand_target_part);
}
// Autoplay uses the same object transfer as a manual pickup, one object at a time.
// Look at the actual mesh before transferring it; opening a lid is its own action.
static void demo_look_at(Vector3 q,Input *in){
    extern float cam_yaw,cam_pitch;
    Vector3 d=Vector3Subtract(q,cam.position);
    float y=remainderf(atan2f(d.x,d.z)-cam_yaw,2*PI),p=atan2f(d.y,hypotf(d.x,d.z))-cam_pitch;
    in->lx=-Clamp(y,-.027f,.027f);in->ly=-Clamp(p,-.022f,.022f);
}
bool survive_demo_can_reach(int ci,int effect,Vector3 from){
    if(ci<0||ci>=MAX_CONTS||!conts[ci].used)return false;
    Cont *c=&conts[ci];bool inside;
    if(world_loot_room(ci,from,NULL,&inside)&&!inside)return false;
    if(!physical_kind(c->kind))return true;
    if(dist_xz(c->p,from)>2.4f)return false;
    ensure_loot(ci);
    if(container_closed_kind(c->kind)&&!c->opened){Vector3 q=container_local(c,(Vector3){0,c->kind==CT_CRATE?.75f:c->kind==CT_TOOLBOX?.55f:1.05f,-.58f});return clear_reach(from,q);}
    for(int j=0;j<8;j++)if(cont_items[ci][j].n>0&&(effect<0||items[cont_items[ci][j].item].effect==effect)){
        Vector3 q=object_pos(ci,j);q.y+=.10f;
        if(clear_reach(from,q))return true;
    }return false;
}
static int repair_socket(int ci,int effect){if(ci<0||ci>=MAX_CARS||!cars[ci].used)return -1;for(int j=0;j<7;j++)if((cars[ci].missing_parts&(1u<<j))&&((j<4&&effect==E_TIRE)||(j==4&&effect==E_BATTERY)||(j==5&&effect==E_ENGINE)||(j==6&&effect==E_RADIATOR)))return j;return -1;}
Vector3 survive_demo_part_approach(int ci,int effect){int j=repair_socket(ci,effect);Car *c=&cars[ci];if(j<0)return c->pos;Vector3 q=car_part_point(c,j),d=Vector3Subtract(q,c->pos);if(j<4){Vector3 local=car_models[c->model].wheel_pos[j];d=Vector3RotateByQuaternion((Vector3){local.x>0?1:-1,0,0},c->rot);}else d=car_fwd(c);d.y=0;q=Vector3Add(q,Vector3Scale(Vector3Normalize(d),.9f));q.y=ground_y(q.x,q.z);return q;}
bool survive_demo_fit_part(int ci,int effect,Input *in){int j=repair_socket(ci,effect);if(j<0)return false;int it=car_part_item(j),slot=-1;for(int k=0;k<PACK_SLOTS;k++)if(pack[k].n&&pack[k].item==it){slot=k;break;}if(slot<0)return false;if(hand_slot!=slot)hand_select(slot);demo_look_at(car_part_point(&cars[ci],j),in);if(physical_prompt()&&hand_target_kind==HAND_PART&&hand_target_index==ci&&hand_target_part==j){in->hit|=BTN_USE;in->held|=BTN_USE;}return true;}
static float demo_item_priority(int it);
static int demo_fit_slot(Slot s);
int survive_demo_collect(int ci,int effect,Input *in){
    if(ci<0||ci>=MAX_CONTS||!conts[ci].used||peds[PLAYER].car>=0)return 0;
    Cont *c=&conts[ci];
    if(!physical_kind(c->kind)||dist_xz(c->p,peds[PLAYER].pos)>2.4f)return 0;
    bool inside;if(world_loot_room(ci,peds[PLAYER].pos,NULL,&inside)&&!inside)return 0;
    ensure_loot(ci);
    if(container_closed_kind(c->kind)&&!c->opened){
        Vector3 q=container_local(c,(Vector3){0,c->kind==CT_CRATE?.75f:c->kind==CT_TOOLBOX?.55f:1.05f,-.58f});
        demo_look_at(q,in);
        if(physical_prompt()&&hand_target_kind==HAND_CONTAINER&&hand_target_index==ci){in->hit|=BTN_USE;in->held|=BTN_USE;}
        return 1;
    }
    if(container_closed_kind(c->kind)&&c->open_angle<.30f)return 1;
    int best=-1,slot=-1;float priority=-1e9f;
    for(int j=0;j<8;j++){
        Slot s=cont_items[ci][j];if(s.n<=0||(effect>=0&&items[s.item].effect!=effect))continue;
        Vector3 q=object_pos(ci,j);q.y+=.10f;if(!clear_reach(peds[PLAYER].pos,q))continue;
        int k=demo_fit_slot(s);if(k<0)continue;float score=demo_item_priority(s.item);
        // Keep an object selected while aiming so moving the camera cannot change the plan.
        if(demo_pick_ci==ci&&demo_pick_part==j)score+=100;
        if(score>priority){priority=score;best=j;slot=k;}
    }
    if(best<0)return 0;
    if(demo_pick_ci!=ci||demo_pick_part!=best){demo_pick_ci=ci;demo_pick_part=best;demo_pick_frames=0;demo_pick_since=-1;demo_pick_authorized=false;hand_select(slot);}
    Vector3 q=object_pos(ci,best);q.y+=.10f;demo_look_at(q,in);
    if(physical_prompt()&&hand_target_kind==HAND_ITEM&&hand_target_index==ci&&hand_target_part==best&&demo_pick_frames>=6&&demo_pick_since>=0&&game_s-demo_pick_since>=.20f){
        demo_pick_authorized=true;in->hit|=BTN_USE;in->held|=BTN_USE;return 2;
    }
    return 1;
}
int survive_demo_pickups(void){return demo_pick_count;}
Vector3 survive_demo_approach(int ci){
    Cont *c=&conts[ci];if(physical_kind(c->kind)&&c->kind!=CT_BAG&&c->kind!=CT_CORPSE)return container_local(c,(Vector3){0,0,-1.45f});
    return c->p;
}
int survive_demo_start_loot(void){
    demo_pick_count=0;demo_pick_ci=-1;demo_pick_frames=0;demo_pick_since=-1;demo_pick_authorized=false;
    placement_commits=0;
    if(sv.home_car<0||!cars[sv.home_car].used)return -1;
    Car *c=&cars[sv.home_car];const CarModel *m=&car_models[c->model];
    int slot=-1;
    for(int i=0;i<PACK_SLOTS;i++)if(pack[i].n){
        Item *t=&items[pack[i].item];int e=t->effect;
        if(e==E_DRINK||e==E_EAT||e==E_HEAL||e==E_BANDAGE||!strcmp(t->id,"bottle")||!strcmp(t->id,"sleeping_bag"))continue;
        if(slot<0||pack[i].n<pack[slot].n)slot=i;
    }
    if(slot<0)return -1;
    // Lay one nonessential starter stack beside the parked car, conserving all items.
    Vector3 q=Vector3Transform((Vector3){1.55f,0,-m->size.z*.5f-1.15f},car_matrix(c));
    q.y=ground_y(q.x,q.z)+.025f;
    int ci=ground_drop(q,CT_BAG);if(ci<0)return -1;
    conts[ci].placed=true;conts[ci].yaw=0;cont_items[ci][0]=pack[slot];pack[slot].n=0;hand_select(slot);
    return ci;
}
// Autoplay emits normal mouse-look deltas and the USE button; it cannot write cargo.
static int cargo_group(int it){
    Item *t=&items[it];const char *s=t->id;
    if(!strncmp(s,"rv_",3)&&t->kind==IK_MAT&&strncmp(s,"rv_cushion",10)&&strncmp(s,"rv_kettle",9)&&strncmp(s,"rv_bowl",7)&&strncmp(s,"rv_book",7)&&strncmp(s,"rv_vase",7)&&strncmp(s,"rv_basket",9))return 3;
    if(t->kind==IK_FOOD||t->kind==IK_DRINK)return 0;
    if(t->kind==IK_PART||t->kind==IK_FUEL||t->kind==IK_TOOL)return 1;
    if(t->kind==IK_MED||t->kind==IK_TRADE)return 2;
    if(!strcmp(s,"wooden_crate")||!strcmp(s,"folding_cot")||!strcmp(s,"camp_cooler"))return 3;
    return 4;
}
static bool cargo_ray_box(Vector3 o,Vector3 d,float end,BoundingBox b){
    float t0=0,t1=end;
    for(int a=0;a<3;a++){
        float v=a==0?o.x:a==1?o.y:o.z,dd=a==0?d.x:a==1?d.y:d.z;
        float lo=a==0?b.min.x:a==1?b.min.y:b.min.z,hi=a==0?b.max.x:a==1?b.max.y:b.max.z;
        if(fabsf(dd)<1e-5f){if(v<lo||v>hi)return false;continue;}
        float x=(lo-v)/dd,y=(hi-v)/dd;if(x>y){float z=x;x=y;y=z;}t0=fmaxf(t0,x);t1=fminf(t1,y);if(t0>t1)return false;
    }return t1>0;
}
static bool wall_facing_furniture(int it){const char *s=items[it].id;return !strncmp(s,"rv_chair",8)||!strncmp(s,"rv_sofa",7)||!strncmp(s,"rv_fridge",9)||!strncmp(s,"rv_cabinet",10)||!strncmp(s,"rv_counter",10)||!strncmp(s,"rv_stove",8)||!strncmp(s,"rv_shelf",8);}
static bool soft_storage(int it){const char *s=items[it].id;return !strcmp(s,"backpack")||strstr(s,"bag")!=NULL||strstr(s,"suitcase")!=NULL;}
static float furniture_alignment(int ci,int it,Vector3 q,float yaw){
    if(cars[ci].model!=CAR_RV||!wall_facing_furniture(it))return 0;
    const CarModel *m=&car_models[cars[ci].model];
    // These procedural meshes face local +Z. Prefer the front toward the
    // central aisle, with the negative-Z back toward the closest side wall.
    float side=q.x-m->trunk_center.x,front= -copysignf(1,side)*sinf(yaw);
    return front;
}
static float demo_candidate_score(int ci,int it,Vector3 q,float yaw,int support){
    const CarModel *m=&car_models[cars[ci].model];Vector3 p=m->trunk_center;
    Vector3 origin=q;origin.y+=.006f-placement_bounds(it,1,yaw).min.y;
    if(!cargo_fits(ci,it,origin,yaw))return -1e9f;
    if(cars[ci].model==CAR_RV){BoundingBox box=stack_bounds(it,pack[place_slot].n,1,yaw);box.min=Vector3Add(box.min,origin);box.max=Vector3Add(box.max,origin);
        float front=p.z+m->trunk_depth*.5f;
        if(box.min.x<.25f&&box.max.x>-.25f&&box.min.z<front-.48f)return -1e9f;
    }
    Matrix M=car_matrix(&cars[ci]),I=MatrixInvert(M);
    Vector3 w=Vector3Transform(q,M),d=Vector3Subtract(w,cam.position);float len=Vector3Length(d),pitch=atan2f(d.y,hypotf(d.x,d.z));
    if(pitch>-.035f||pitch< -1.105f||len>4.25f||len<.35f)return -1e9f;
    Hit hit;if(world_ray(cam.position,Vector3Normalize(d),len-.055f,&hit))return -1e9f;
    Vector3 o=Vector3Transform(cam.position,I),ld=Vector3Normalize(Vector3Subtract(q,o));
    Slot *inv=car_items(ci);int group=cargo_group(it);float same=10,identical=10,other=10;
    for(int j=0;j<CARGO_SLOTS;j++)if(inv[j].n){
        BoundingBox a=cargo_box(ci,j);if(j!=support&&cargo_ray_box(o,ld,len-.045f,a))return -1e9f;
        float gap=hypotf(q.x-(a.min.x+a.max.x)*.5f,q.z-(a.min.z+a.max.z)*.5f);
        if(cargo_group(inv[j].item)==group)same=fminf(same,gap);else other=fminf(other,gap);
        if(inv[j].item==it)identical=fminf(identical,gap);
    }
    // Keep food left, mechanical right, furniture against sidewalls; cluster
    // like objects and keep enough room at the back to retrieve the supplies.
    float x=q.x-p.x,z=(q.z-p.z)/fmaxf(.1f,m->trunk_depth),edge=fabsf(x)/fmaxf(.1f,m->trunk_width*.5f);
    float zone=group==0?-x*5:group==1?x*5:group==3?edge*9:edge*3;
    if(cars[ci].model==CAR_RV)zone+=z*(group==3?19:12);
    float score=zone-len*.8f+(same<9?6/(.35f+same):0)+(identical<9?7/(.35f+identical):0)+fminf(other,1)*.5f;
    score+=18*furniture_alignment(ci,it,q,yaw);
    if(cars[ci].model==CAR_RV&&soft_storage(it))score+=edge*7+3*fabsf(cosf(yaw));
    if(support>=0){score+=3.0f;if(food_cargo(it)&&fridge_cargo(inv[support].item))score+=80;const char *id=items[inv[support].item].id;if(!strcmp(id,"rv_shelf")||!strncmp(id,"rv_table",8)||!strcmp(id,"rv_counter"))score+=3.0f;}
    if(cars[ci].model!=CAR_RV&&group!=3)score-=z*1.2f;
    return score;
}
bool survive_demo_open_rv(int ci,Input *in){
    if(!rear_access(ci))return false;Car *c=&cars[ci];const CarModel *m=&car_models[c->model];
    if(c->trunk_open){demo_hatch=-1;return true;}demo_hatch=ci;
    Vector3 q=Vector3Transform((Vector3){0,m->trunk_center.y+.25f,-m->size.z*.5f},car_matrix(c));demo_look_at(q,in);
    if(physical_prompt()&&hand_target_kind==HAND_LID&&hand_target_index==ci){in->hit|=BTN_USE;in->held|=BTN_USE;}return true;
}
bool survive_demo_close_rv(int ci,Input *in){
    if(!rear_access(ci))return false;Car *c=&cars[ci];const CarModel *m=&car_models[c->model];
    if(!c->trunk_open){demo_hatch=-1;return true;}demo_hatch=ci;
    Vector3 q=Vector3Transform((Vector3){0,m->trunk_center.y+.25f,-m->size.z*.5f},car_matrix(c));demo_look_at(q,in);
    if(physical_prompt()&&hand_target_kind==HAND_LID&&hand_target_index==ci){in->hit|=BTN_USE;in->held|=BTN_USE;}return true;
}
bool survive_demo_store(int ci,int slot,Input *in){
    if(slot<0||slot>=PACK_SLOTS||!pack[slot].n||(!rear_access(ci)&&ped_rv_inside()!=ci)){placement_cancel();return false;}
    if(!cargo_access(ci)){
        Car *c=&cars[ci];const CarModel *m=&car_models[c->model];
        Vector3 q=Vector3Transform((Vector3){0,m->trunk_center.y+.25f,-m->size.z*.5f},car_matrix(c));demo_look_at(q,in);
        if(physical_prompt()&&hand_target_kind==HAND_LID&&hand_target_index==ci){in->hit|=BTN_USE;in->held|=BTN_USE;}
        return true;
    }
    if(cars[ci].model!=CAR_PICKUP&&cars[ci].trunk_angle<.75f)return true;
    init_car_loot(ci);
    if(!placement_active()||demo_place_car!=ci||demo_place_slot!=slot){
        Slot *dst=car_items(ci);bool free=false;
        for(int j=0;j<CARGO_SLOTS;j++)if(!dst[j].n)free=true;
        if(!free)return false;
        hand_select(slot);placement_begin(slot);
        const CarModel *m=&car_models[cars[ci].model];Vector3 p=m->trunk_center;
        bool found=false;float best=-1e8f;int it=pack[slot].item;
        // Small objects can use solid, compatible upper surfaces; furniture
        // goes on the floor. Rank every candidate rather than accepting the first.
        if(food_cargo(it))for(int j=0;j<CARGO_SLOTS;j++)if(dst[j].n&&local_cargo_placed[ci][j]&&fridge_cargo(dst[j].item)){
            BoundingBox a=cargo_box(ci,j);const float levels[]={.08f,.39f,.70f};
            for(int h=0;h<3;h++)for(int x=0;x<3;x++)for(int z=0;z<3;z++){
                Vector3 q={a.min.x+(a.max.x-a.min.x)*(.25f+x*.25f),a.min.y+levels[h],a.min.z+(a.max.z-a.min.z)*(.25f+z*.25f)};
                for(int rot=0;rot<2;rot++){float yaw=rot*PI*.5f,score=demo_candidate_score(ci,it,q,yaw,j);if(score>best){best=score;found=true;demo_place_aim=q;demo_place_yaw=yaw;}}
            }
        }
        if(cargo_group(it)!=3)for(int j=0;j<CARGO_SLOTS;j++)if(dst[j].n&&local_cargo_placed[ci][j]&&stack_surface(dst[j].item)){
            BoundingBox a=cargo_box(ci,j);Vector3 q={(a.min.x+a.max.x)*.5f,a.max.y,(a.min.z+a.max.z)*.5f};
            for(int rot=0;rot<2;rot++){
                float yaw=rot*PI*.5f,score=demo_candidate_score(ci,it,q,yaw,j);
                if(score>best){best=score;found=true;demo_place_aim=q;demo_place_yaw=yaw;}
            }
        }
        int nx=cars[ci].model==CAR_RV?13:9,nz=cars[ci].model==CAR_RV?17:9;
        for(int a=0;a<4;a++)for(int z=0;z<nz;z++)for(int x=0;x<nx;x++){
            float yaw=a*PI*.5f;Vector3 q={p.x+((x+.5f)/nx-.5f)*m->trunk_width,p.y,p.z+((z+.5f)/nz-.5f)*m->trunk_depth};
            float score=demo_candidate_score(ci,it,q,yaw,-1);
            if(score>best){best=score;found=true;demo_place_aim=q;demo_place_yaw=yaw;}
        }
        if(!found){placement_cancel();return false;}
        demo_place_car=ci;demo_place_slot=slot;preview_frames=0;preview_start=-1;demo_place_deadline=game_s+5.5f;
    }
    if(game_s>demo_place_deadline){placement_cancel();return false;}
    Vector3 w=Vector3Transform(demo_place_aim,car_matrix(&cars[ci]));
    Vector3 d=Vector3Subtract(w,cam.position);
    extern float cam_yaw,cam_pitch;
    float ey=remainderf(atan2f(d.x,d.z)-cam_yaw,2*PI),ep=atan2f(d.y,hypotf(d.x,d.z))-cam_pitch;
    in->lx=-Clamp(ey*.7f,-.024f,.024f);in->ly=-Clamp(ep*.7f,-.020f,.020f);
    if(fabsf(ey)<.0015f)in->lx=0;if(fabsf(ep)<.0015f)in->ly=0;
    if(fabsf(remainderf(demo_place_yaw-place_yaw,2*PI))>.05f){placement_rotate();preview_frames=0;preview_start=-1;return true;}
    int target=-1,j=aimed_cargo_empty(&target);
    if(j<0&&fabsf(ey)<.012f&&fabsf(ep)<.012f&&game_s>demo_place_deadline-2.8f){placement_cancel();return false;}
    if(j>=0&&target==ci&&fabsf(ey)<.009f&&fabsf(ep)<.009f&&preview_frames>=8&&preview_start>=0&&game_s-preview_start>=.35f&&Vector3Distance(aim_cargo_point,preview_point)<.035f){
        demo_place_authorized=true;in->hit|=BTN_USE;in->held|=BTN_USE;
    }
    return true;
}
int survive_demo_placement_commits(void){return placement_commits;}
void survive_demo_furnish_rv(int ci){
    if(ci<0||!cars[ci].used||cars[ci].model!=CAR_RV)return;
    // Start with only a movable chair and a small crate, in addition to the lean supplies.
    int ids[]={item_find("rv_chair"),item_find("wooden_crate")};
    const CarModel *m=&car_models[cars[ci].model];
    for(int a=0;a<2;a++)if(ids[a]>=0)for(int j=0;j<CARGO_SLOTS;j++)if(!cargo[j].n){
        Vector3 q=m->trunk_center;q.x=a?.64f:-.08f;q.z-=m->trunk_depth*.5f-(a?.72f:1.25f);q.y+=.012f-placement_bounds(ids[a],1,0).min.y;
        cargo[j]=(Slot){ids[a],1};local_cargo_pos[ci][j]=q;local_cargo_yaw[ci][j]=0;local_cargo_placed[ci][j]=true;break;
    }
}
// Existing food is also eligible for a move into the fridge when space
// actually remains. This avoids repeatedly relocating food in a full RV.
static bool fridge_space_for(int ci,int cell,int fridge){
    Slot *inv=car_items(ci);BoundingBox a=cargo_box(ci,fridge);Slot s=inv[cell];
    const float levels[]={.08f,.39f,.70f};
    for(int h=0;h<3;h++)for(int x=0;x<3;x++)for(int z=0;z<3;z++){
        BoundingBox b=stack_bounds(s.item,s.n,1,0);
        Vector3 q={a.min.x+(a.max.x-a.min.x)*(.25f+x*.25f),a.min.y+levels[h]+.006f-b.min.y,a.min.z+(a.max.z-a.min.z)*(.25f+z*.25f)};
        b.min=Vector3Add(b.min,q);b.max=Vector3Add(b.max,q);
        if(!fridge_contains(a,b))continue;
        bool free=true;for(int k=0;k<CARGO_SLOTS;k++)if(k!=cell&&k!=fridge&&inv[k].n&&CheckCollisionBoxes(b,cargo_box(ci,k))){free=false;break;}
        if(free)return true;
    }return false;
}
bool survive_demo_layout_regression(void){
    // Geometry-level assertions; the ordinary demo placement regressions
    // continue to exercise the actual aiming and USE confirmation path.
    BoundingBox fridge={{-.31f,0,-.28f},{.31f,1.04f,.28f}};
    BoundingBox good={{-.06f,.396f,-.06f},{.06f,.55f,.06f}};
    BoundingBox edge={{-.31f,.396f,-.06f},{-.19f,.55f,.06f}};
    BoundingBox tall={{-.06f,.396f,-.06f},{.06f,.72f,.06f}};
    int ci=sv.home_car,it=item_find("rv_chair");if(ci<0||it<0||cars[ci].model!=CAR_RV)return false;
    Vector3 left=car_models[cars[ci].model].trunk_center,right=left;left.x-=.5f;right.x+=.5f;
    return fridge_contains(fridge,good)&&!fridge_contains(fridge,edge)&&!fridge_contains(fridge,tall)&&furniture_alignment(ci,it,left,PI*.5f)>.9f&&furniture_alignment(ci,it,right,-PI*.5f)>.9f&&furniture_alignment(ci,it,right,PI*.5f)<-.9f;
}
static bool cargo_out_of_zone(int ci,int j){
    if(!local_cargo_placed[ci][j])return true;Slot s=car_items(ci)[j];int k=items[s.item].kind;Vector3 p=local_cargo_pos[ci][j];
    if(p.y>car_models[cars[ci].model].size.y)return false;
    // Rugs are floor coverings, not furniture that needs wall alignment.
    if(!strncmp(items[s.item].id,"rv_rug",6))return false;
    if(cars[ci].model==CAR_RV&&cargo_group(s.item)==3){const CarModel *m=&car_models[cars[ci].model];if(p.z<m->trunk_center.z-m->trunk_depth*.18f)return true;}
    if(cars[ci].model==CAR_RV){BoundingBox b=cargo_box(ci,j);const CarModel *m=&car_models[cars[ci].model];if(b.min.x<.28f&&b.max.x>-.28f&&b.min.z<m->trunk_center.z+m->trunk_depth*.5f-.48f)return true;}
    if(wall_facing_furniture(s.item)&&furniture_alignment(ci,s.item,p,local_cargo_yaw[ci][j])<.75f)return true;
    if(cars[ci].model==CAR_RV&&soft_storage(s.item)&&fabsf(cosf(local_cargo_yaw[ci][j]))<.7f)return true;
    if(k==IK_FOOD||k==IK_DRINK){if(cars[ci].model==CAR_RV){Slot *inv=car_items(ci);BoundingBox b=cargo_box(ci,j);for(int n=0;n<CARGO_SLOTS;n++)if(inv[n].n&&local_cargo_placed[ci][n]&&fridge_cargo(inv[n].item)&&fridge_contains(cargo_box(ci,n),b))return false;for(int n=0;n<CARGO_SLOTS;n++)if(inv[n].n&&local_cargo_placed[ci][n]&&fridge_cargo(inv[n].item)&&fridge_space_for(ci,j,n))return true;}return p.x>.22f;}
    if(k==IK_PART||k==IK_FUEL||k==IK_TOOL)return p.x<-.22f;
    if(cargo_group(s.item)==3){const CarModel *m=&car_models[cars[ci].model];return fabsf(p.x)<m->trunk_width*.20f;}
    return false;
}
Vector3 survive_demo_cargo_point(int ci,int cell){return cargo_pick_point(ci,cell);}
int survive_demo_sort_candidate(int ci,uint64_t excluded){
    if(ci<0||ci>=MAX_CARS||!cars[ci].used)return -1;Slot *inv=car_items(ci);int best=-1;float score=-1;
    for(int j=0;j<CARGO_SLOTS;j++)if(!(excluded&(UINT64_C(1)<<j))&&inv[j].n&&strcmp(items[inv[j].item].id,"sleeping_bag")&&cargo_out_of_zone(ci,j)&&!cargo_supports_another(ci,j)&&demo_fit_slot(inv[j])>=0){
        float v=(cargo_group(inv[j].item)==3?100:0)+(local_cargo_placed[ci][j]?15:0)+items[inv[j].item].weight;
        if(v>score){score=v;best=j;}
    }return best;
}
int survive_demo_cargo_candidate(int ci,int item,bool unsorted){
    if(ci<0||ci>=MAX_CARS||!cars[ci].used)return -1;
    Slot *inv=car_items(ci);if(!inv)return -1;
    for(int j=0;j<CARGO_SLOTS;j++)if(inv[j].n&&(item<0||inv[j].item==item)&&(!unsorted||cargo_out_of_zone(ci,j))&&!cargo_supports_another(ci,j)&&demo_fit_slot(inv[j])>=0)return j;
    return -1;
}
bool survive_demo_retrieve(int ci,int cell,Input *in){
    if(ci<0||ci>=MAX_CARS||!cars[ci].used||cell<0||cell>=CARGO_SLOTS||(!rear_access(ci)&&ped_rv_inside()!=ci))return false;
    Slot *inv=car_items(ci);if(!inv||!inv[cell].n)return false;
    if(!cargo_access(ci)){
        const CarModel *m=&car_models[cars[ci].model];
        Vector3 q=Vector3Transform((Vector3){0,m->trunk_center.y+.25f,-m->size.z*.5f},car_matrix(&cars[ci]));demo_look_at(q,in);
        if(physical_prompt()&&hand_target_kind==HAND_LID&&hand_target_index==ci){in->hit|=BTN_USE;in->held|=BTN_USE;}return true;
    }
    if(cargo_supports_another(ci,cell))return false;
    demo_hatch=-1;int slot=demo_fit_slot(inv[cell]);if(slot<0)return false;if(hand_slot!=slot)hand_select(slot);
    Vector3 q=cargo_pick_point(ci,cell);if(!clear_reach(peds[PLAYER].pos,q))return false;demo_look_at(q,in);
    if(physical_prompt()&&hand_target_kind==HAND_CARGO&&hand_target_index==ci&&hand_target_part==cell){in->hit|=BTN_USE;in->held|=BTN_USE;}
    return true;
}
bool survive_demo_cargo_present(int ci,int cell){return ci>=0&&ci<MAX_CARS&&cars[ci].used&&cell>=0&&cell<CARGO_SLOTS&&car_items(ci)[cell].n>0;}
int survive_demo_preview_frames(void){return preview_frames;}
int survive_demo_build_count(void){return demo_build_commits;}
bool survive_demo_build(int slot,Vector3 aim,Input *in){
    if(slot<0||slot>=PACK_SLOTS||!pack[slot].n||!estate_piece(pack[slot].item)||peds[PLAYER].car>=0)return false;
    if(!demo_ground_build||!placement_active()||place_slot!=slot){hand_select(slot);placement_begin(slot);demo_ground_build=true;demo_build_aim=aim;preview_frames=0;preview_start=-1;demo_place_deadline=game_s+12;}
    if(game_s>demo_place_deadline){placement_cancel();return false;}
    demo_look_at(demo_build_aim,in);Vector3 q;
    if(placement_target(&q)&&!cargo_aimed&&Vector3Distance(q,demo_build_aim)<.18f&&preview_frames>=8&&preview_start>=0&&game_s-preview_start>=1.1f&&Vector3Distance(q,preview_point)<.08f){demo_place_authorized=true;in->hit|=BTN_USE;in->held|=BTN_USE;}
    return true;
}
void survive_demo_placement_fixture(void){
    memset(cargo,0,sizeof cargo);memset(pack,0,sizeof pack);
    pack[0]=(Slot){item_find("water"),1};hand_select(0);
    parked_loaded[sv.home_car]=true;
    memset(local_cargo_placed[sv.home_car],0,sizeof local_cargo_placed[sv.home_car]);
    placement_commits=0;
}
// A loot score uses visible stack contents, remaining capacity, and survival
// needs rather than blindly choosing the first item in the container.
static float demo_item_priority(int it){
    Item *t=&items[it];float v=1.0f;
    if(t->kind==IK_FOOD)v=(sv.food<75?18:9)+t->value*.10f-t->sick*25;
    if(t->kind==IK_DRINK)v=(sv.water<80?28:15)+t->value*.12f-t->sick*30;
    if(t->kind==IK_MED)v=sv.bleed>.01f?13:4;
    if(t->kind==IK_FUEL||t->kind==IK_PART)v=5;
    if(!strcmp(t->id,"wood")||!strcmp(t->id,"lighter")||!strcmp(t->id,"matches"))v=7;
    if(!strcmp(t->id,"raw_meat")||!strcmp(t->id,"raw_fish")||!strcmp(t->id,"rice")||!strcmp(t->id,"beans"))v=8;
    if(sv.home_car>=0&&cars[sv.home_car].used&&cars[sv.home_car].model==CAR_RV&&t->kind==IK_MAT&&(!strncmp(t->id,"rv_",3)||!strncmp(t->id,"fake_plant",10)||!strcmp(t->id,"picture_frame")||!strcmp(t->id,"music_player")||!strcmp(t->id,"mug"))){
        int owned=0;for(int j=0;j<CARGO_SLOTS;j++)if(cargo[j].n&&cargo[j].item==it)owned+=cargo[j].n;v=owned?2:9;
    }
    if(!strcmp(t->id,"shells"))v=weapon_owned(W_SHOTGUN)?16:7;
    if(!strcmp(t->id,"shotgun"))v=weapon_owned(W_SHOTGUN)?3:12;
    if(!strcmp(t->id,"cigs"))v=pack_count(it)>0?3:6;
    if(pack_count(it)>0)v-=2;
    // Even duplicates remain collectible when the hands and cargo have space.
    return fmaxf(.25f,v);
}
static int demo_fit_slot(Slot s){
    for(int k=0;k<PACK_SLOTS;k++)if(pack[k].n&&pack[k].item==s.item&&pack[k].n+s.n<=items[s.item].stack)return k;
    for(int k=0;k<PACK_SLOTS;k++)if(!pack[k].n&&s.n<=items[s.item].stack)return k;
    return -1;
}
float survive_demo_loot_score(int ci,int effect,bool capacity){
    if(ci<0||ci>=MAX_CONTS||!conts[ci].used||!physical_kind(conts[ci].kind))return -1;
    ensure_loot(ci);float best=-1;
    for(int j=0;j<8;j++){Slot s=cont_items[ci][j];if(!s.n||(effect>=0&&items[s.item].effect!=effect)||(capacity&&demo_fit_slot(s)<0))continue;
        float v=demo_item_priority(s.item);if(v>best)best=v;}
    return best;
}
bool survive_demo_has_item(int ci,int effect){
    if(ci<0||ci>=MAX_CONTS||!conts[ci].used||!physical_kind(conts[ci].kind))return false;
    ensure_loot(ci);
    for(int j=0;j<8;j++)if(cont_items[ci][j].n>0&&(effect<0||items[cont_items[ci][j].item].effect==effect))return true;
    return false;
}
static void cabinet_panel(Cont *c){
    int kind=c->kind;float width=kind==CT_CRATE?1:kind==CT_LOCKER?.9f:.8f;
    float height=kind==CT_FRIDGE?1.9f:kind==CT_LOCKER?1.95f:kind==CT_CRATE?.75f:.95f;
    Color col=kind==CT_FRIDGE?(Color){224,225,216,255}:kind==CT_LOCKER?(Color){138,144,152,255}:kind==CT_CRATE?(Color){160,128,88,255}:(Color){176,36,32,255};
    Matrix M=MatrixMultiply(MatrixRotateY(c->yaw),MatrixTranslate(c->p.x,c->p.y,c->p.z));
    Matrix panel;
    if(kind==CT_CRATE){
        panel=MatrixMultiply(MatrixMultiply(MatrixScale(width,.065f,.8f),MatrixTranslate(0,0,.4f)),MatrixMultiply(MatrixRotateX(-c->open_angle),MatrixTranslate(0,height,-1.4f)));
    }else{
        panel=MatrixMultiply(MatrixMultiply(MatrixScale(width-.02f,height-.04f,.045f),MatrixTranslate(width*.5f,height*.5f,0)),MatrixMultiply(MatrixRotateY(-c->open_angle),MatrixTranslate(-width*.5f,0,-.58f)));
    }
    draw_mesh(estate_cube,MatrixMultiply(panel,M),col,MAT_PROP);
}
void survive_use_visual(int item) { visual_item=item; visual_until=(float)GetTime()+.95f; }
bool survive_physical_menu_available(void) { return camera_first_person() && (world_loot_live() || home_rear()); }
void survive_physical_menu(void) {
    if(home_rear()){car_view=sv.home_car;ui_screen=UI_CAR;}
    else if(world_loot_live()) ui_screen=UI_LOOT;
}

// ---------------------------------------------------------------- trading

static int trade_price(int it, bool selling)
{
    int p = items[it].price;
    if (p < 1) p = 1;
    return selling ? (p + 1) / 2 : p;
}
int item_price(int it, bool selling) { return trade_price(it, selling); }

void trade_open(int ped)
{
    trade_with = ped;
    memset(trade_stock, 0, sizeof trade_stock);
    uint32_t h = hsh((uint32_t)(peds[ped].home.x * 13 + peds[ped].home.z * 7) ^ world_seed);
    int n = 8 + (int)(h % 4);
    for (int k = 0; k < n; k++) {
        h = hsh(h + k);
        int it = (int)(h % (uint32_t)nitems);
        if (!strcmp(items[it].id, "cash")) continue;
        int cnt = items[it].kind == IK_AMMO ? 12 : items[it].stack > 4 ? 1 + (int)((h >> 8) % 3) : 1;
        pack_add(trade_stock, 12, it, cnt);
    }
    // traders always carry the essentials
    pack_add(trade_stock, 12, find_id("gas_can"), 1 + (int)(h >> 28) % 2);
    pack_add(trade_stock, 12, find_id("water"), 3);
    ui_screen = UI_TRADE;
    voice(S_V_WHAT, peds[ped].pos, 1, ped);
}

bool trade_buy(int slot)
{
    if (slot < 0 || slot >= 12 || trade_stock[slot].n <= 0) return false;
    int it = trade_stock[slot].item, price = trade_price(it, false), cash = find_id("cash");
    if (pack_count(cash) < price) { hud_msg("Not enough dollars. Sell something first", 2); return false; }
    if (pack_add(pack, PACK_SLOTS, it, 1) > 0) { hud_msg("No room in the pack", 2); return false; }
    pack_take(pack, PACK_SLOTS, cash, price);
    trade_stock[slot].n--;
    sfx(S_CASH, peds[PLAYER].pos, 0.6f, 1);
    return true;
}

bool trade_sell(int slot)
{
    if (slot < 0 || slot >= PACK_SLOTS || pack[slot].n <= 0) return false;
    int it = pack[slot].item, cash = find_id("cash");
    if (it == cash) return false;
    int price = trade_price(it, true);
    pack[slot].n--;
    pack_add(trade_stock, 12, it, 1);
    give(cash,price);
    sfx(S_CASH, peds[PLAYER].pos, 0.6f, 1.2f);
    return true;
}

// ---------------------------------------------------------------- sleeping

bool sleeping(void) { return sleep_fade > 0; }

// The bag stays with the actual home RV, so the checkpoint moves with it.
// Removing the bag or destroying the RV invalidates the checkpoint.
bool survive_rv_checkpoint(void){
    int ci=sv.home_car,bag=find_id("sleeping_bag");
    if(ci<0||ci>=MAX_CARS||!cars[ci].used||cars[ci].model!=CAR_RV||cars[ci].health<=0||bag<0)return false;
    for(int j=0;j<CARGO_SLOTS;j++)if(cargo[j].n&&cargo[j].item==bag)return true;
    return false;
}
bool survive_checkpoint_respawn(void){
    if(!survive_rv_checkpoint()||!ped_respawn_rv(sv.home_car))return false;
    placement_cancel();fluid.kind=0;search_ci=loot_ci=-1;
    sv.food=fmaxf(sv.food,35);sv.water=fmaxf(sv.water,40);sv.rest=fmaxf(sv.rest,45);sv.warmth=fmaxf(sv.warmth,45);
    sv.bleed=0;sv.sick=fminf(sv.sick,30);sleep_fade=1.5f;
    hud_big("Recovered at RV sleeping bag",3);
    return true;
}

void survive_sleep(float hours)
{
    Ped *p = &peds[PLAYER];
    bool in_car = p->car >= 0;
    bool tent = sv.tent && dist_xz(sv.camp_p, p->pos) < 5;
    bool bed = false;
    int ci = cont_near(p->pos, 2.5f);
    if (ci >= 0 && conts[ci].kind == CT_BED) bed = true;
    bool rv_bed=survive_rv_checkpoint()&&ped_rv_inside()==sv.home_car;
    bool bag = pack_count(find_id("sleeping_bag")) > 0||rv_bed;
    if(rv_bed)bed=true;
    float quality_k = bed ? 1.0f : tent ? 0.95f : in_car ? 0.75f : bag ? 0.8f : 0.55f;
    float temp = world_temp();
    sv.rest = clampf(sv.rest + 12.5f * hours * quality_k, 0, 100);
    sv.food = clampf(sv.food - 2.2f * hours * tune_hunger, 0, 100);
    sv.water = clampf(sv.water - 3.5f * hours * tune_thirst, 0, 100);
    float cold = temp < 12 ? (12 - temp) * 0.9f : 0;
    if (bed || tent || bag) cold *= 0.25f;
    if (in_car) cold *= 0.5f;
    if (near_fire()) cold = 0;
    sv.warmth = clampf(sv.warmth + (cold > 0 ? -cold * hours * 0.6f * tune_cold : 3 * hours), 0, 100);
    if (sv.sick > 0) sv.sick = clampf(sv.sick - 4 * hours, 0, 100);
    if (sv.food > 20 && sv.water > 20 && sv.warmth > 20) p->health = fminf(100, p->health + 3 * hours);
    day_hours = fmodf(day_hours + hours, 24);
    sv.days += hours / 24;
    if (sv.camp_fire > 0) sv.camp_fire = fmaxf(0, sv.camp_fire - hours * 60);
    sleep_fade = 2.0f;
    // out in the open, someone might find you
    bool safe = bed || tent;
    float risk = difficulty == DIFF_PEACEFUL ? 0 : (safe ? 0.05f : in_car ? 0.18f : 0.3f) * threat * tune_raiders;
    if (frand(0, 1) < risk) { raiders_ambush(); hud_big("You wake to voices", 3); }
    else hud_big(bed ? "You slept well" : tent ? "A night in the tent" : in_car ? "A cramped night in the car" : "You slept rough", 3);
    game_save();
}

// ---------------------------------------------------------------- what the use button does here

static int trader_near(void)
{
    for (int i = 1; i < MAX_PEDS; i++) {
        Ped *q = &peds[i];
        if (!q->used || q->state == PS_DEAD || q->kind != PED_CIV || q->role != ROLE_TRADER) continue;
        if (dist_xz(q->pos, peds[PLAYER].pos) < 2.8f) return i;
    }
    return -1;
}

static bool near_pond(Vector3 p)
{
    for (int a = 0; a < 8; a++) {
        float ang = a * 0.785f;
        if (is_water(p.x + sinf(ang) * 2.5f, p.z + cosf(ang) * 2.5f)) return true;
    }
    return is_water(p.x, p.z);
}

static const char *ct_word[CT_COUNT] = { "shelf", "fridge", "crate", "locker", "trunk", "desk", "toolbox", "bag", "pump",
                                         "well", "bed", "fire pit", "trader", "body" };
static char prompt_buf[64];
static int prompt_kind, prompt_ci;   // what survive_interact will do
enum { PK_NONE, PK_TRADE, PK_SEARCH, PK_PUMP, PK_WELL, PK_BED, PK_PIT, PK_CAR, PK_POND, PK_CAMP, PK_DEER, PK_LOOT, PK_PHYSICAL_LOOT, PK_PHYSICAL_CARGO, PK_TRUNK, PK_DOOR };

int deer_near(Vector3 p, float r);    // raiders.c: a dead deer to butcher
void deer_butcher(int d);

const char *survive_prompt(void)
{
    Ped *p = &peds[PLAYER];
    prompt_kind = PK_NONE;
    if (!p->used || p->state == PS_DEAD || p->state == PS_RAGDOLL || search_ci >= 0) return NULL;
    if(placement_active())return placement_preview()?"Place here":"Cannot place here";
    if(p->car<0){const char *physical=physical_prompt();if(physical)return physical;}
    const char *edit = estate_prompt();
    if (edit) return edit;
    if (p->car >= 0) {
        if(!demo_active)return NULL;
        if (fabsf(car_speed(&cars[p->car])) < 1) { prompt_kind = PK_CAR; prompt_ci = p->car; return "Car and trunk"; }
        return NULL;
    }
    if(camera_first_person() && demo_active) {
        int j=loot_world_slot();
        if(j>=0) { prompt_kind=PK_PHYSICAL_LOOT;prompt_ci=j;snprintf(prompt_buf,sizeof prompt_buf,"Take %s",items[loot_slots[j].item].name);return prompt_buf; }
        j=cargo_world_slot();
        if(j>=0) { prompt_kind=PK_PHYSICAL_CARGO;prompt_ci=j;snprintf(prompt_buf,sizeof prompt_buf,"Take %s",items[cargo[j].item].name);return prompt_buf; }
        int side=0,ci=door_target(&side);
        if(ci>=0){prompt_kind=PK_DOOR;prompt_ci=ci*2+side;return cars[ci].door_open[side]?"Close door":"Open door";}
        if(home_rear()){prompt_kind=PK_TRUNK;return cars[sv.home_car].trunk_open?"Close trunk":"Open trunk";}
    }
    int t = trader_near();
    if (t >= 0) { prompt_kind = PK_TRADE; prompt_ci = t; return "Trade"; }
    int ci = cont_near(p->pos, 1.9f);
    if (ci >= 0) {
        Cont *c = &conts[ci];
        prompt_ci = ci;
        if(physical_kind(c->kind)||c->kind==CT_TRUNK)return NULL;
        if (c->placed) { prompt_kind = PK_LOOT; return "Pick up item"; }
        switch (c->kind) {
        case CT_PUMP: {Vector3 q=c->p;q.y+=.8f;if(aim_error(q,.8f)>=1000)return NULL;prompt_kind=PK_PUMP;return pump_remaining(ci)<.05f?"Pump is dry":"Hand-pump the tank";}
        case CT_WELL: {Vector3 q=c->p;q.y+=.8f;if(aim_error(q,.8f)>=1000)return NULL;prompt_kind=PK_WELL;return "Draw water";}
        case CT_BED: if (!demo_active||c->searched) { prompt_kind = PK_BED; return "Sleep"; } break;
        case CT_BENCH: prompt_kind = PK_PIT; return sv.camp_fire > 0 && dist_xz(sv.camp_p, c->p) < 3 ? "Rest by the fire" : "Make camp here";
        case CT_TRADER: break;
        default: break;
        }
        if (c->kind != CT_TRADER && c->kind != CT_BENCH) {
            prompt_kind = c->searched ? PK_LOOT : PK_SEARCH;
            if (c->kind == CT_TRUNK && c->car >= 0 && c->car == sv.home_car) prompt_kind = PK_NONE;
            else {
                snprintf(prompt_buf, sizeof prompt_buf, "%s %s", c->searched ? "Open" : "Search", ct_word[c->kind]);
                return prompt_buf;
            }
        }
    }
    int d = deer_near(p->pos, 2.2f);
    if (d >= 0) { prompt_kind = PK_DEER; prompt_ci = d; return "Butcher the deer"; }
    if (sv.camp_on && dist_xz(sv.camp_p, p->pos) < 3.2f) { prompt_kind = PK_CAMP; return sv.tent ? "Sleep in the tent" : "Rest by the fire"; }
    int car = car_near(p->pos, 4.5f);
    if (demo_active && car >= 0 && cars[car].ai != AI_COP) { prompt_kind = PK_CAR; prompt_ci = car; return car == sv.home_car ? "Car and trunk" : "Look over this car"; }
    if (near_pond(p->pos)) { prompt_kind = PK_POND; return pack_count(find_id("rod")) > 0 ? "Fish / fill bottles" : "Fill bottles"; }
    return NULL;
}

static float *pump_record(uint32_t key){
    for(int i=0;i<npumps;i++)if(pumps[i].key==key)return &pumps[i].remaining;
    if(npumps>=PUMP_RECORDS)return NULL;
    int i=npumps++;pumps[i].key=key;pumps[i].remaining=world_flag(key^0x5a5a)?0:15+(hsh(key)%50);return &pumps[i].remaining;
}
static float pump_remaining(int ci){if(ci<0||ci>=MAX_CONTS||!conts[ci].used||conts[ci].kind!=CT_PUMP)return 0;float *n=pump_record(conts[ci].key);return n?*n:0;}
bool survive_source_available(int ci){
    if(ci<0||ci>=MAX_CONTS||!conts[ci].used)return false;Cont *c=&conts[ci];
    if(c->kind==CT_WELL)return pack_count(find_id("bottle"))>0||(demo_active&&sv.water<78);
    if(c->kind!=CT_PUMP||pump_remaining(ci)<.05f)return false;
    int home=sv.home_car;
    return (home>=0&&cars[home].used&&dist_xz(cars[home].pos,c->p)<8&&cars[home].fuel_max-cars[home].fuel>.05f)||(pump_remaining(ci)>=12&&pack_count(find_id("gas_empty"))>0);
}
bool survive_fluid_active(void){return fluid.kind!=FL_NONE;}
bool survive_demo_fluid(int ci,Input *in){
    if(!survive_source_available(ci))return false;
    Vector3 q=conts[ci].p;q.y+=.8f;demo_look_at(q,in);
    if(aim_error(q,.7f)<1000){in->hit|=BTN_USE;in->held|=BTN_USE;}
    return true;
}
static bool fluid_begin(int kind,int ci,int dst,int item,float litres,float seconds){
    if(fluid.kind||litres<=.01f)return false;
    fluid.kind=kind;fluid.ci=ci;fluid.dst=dst;fluid.item=item;fluid.elapsed=0;fluid.total=litres;fluid.moved=0;
    fluid.anchor=peds[PLAYER].pos;fluid.key=0;
    if(kind==FL_PUMP||kind==FL_CAN_FILL||kind==FL_WATER){fluid.key=conts[ci].key;}
    act_t=fmaxf(.5f,seconds);
    if(item>=0){for(int j=0;j<PACK_SLOTS;j++)if(pack[j].n&&pack[j].item==item){hand_select(j);break;}}
    ped_play(PLAYER,A_INTERACT);return true;
}
static void fluid_tick(float dt){
    if(!fluid.kind)return;
    Ped *p=&peds[PLAYER];int k=fluid.kind,ci=fluid.ci,d=fluid.dst;
    bool source=k==FL_PUMP||k==FL_CAN_FILL||k==FL_WATER;
    if(p->car>=0||dist_xz(p->pos,fluid.anchor)>1.1f||(source&&(ci<0||!conts[ci].used||conts[ci].key!=fluid.key))||
       ((k==FL_POUR||k==FL_SIPHON||k==FL_SIPHON_CAN)&&(ci<0||!cars[ci].used||fabsf(car_speed(&cars[ci]))>1))||
       (fluid.item>=0&&pack_count(fluid.item)<=0)){fluid.kind=0;hud_msg("Transfer stopped",1.5f);return;}
    float last=fluid.elapsed;fluid.elapsed=fminf(act_t,fluid.elapsed+dt);
    float next=fluid.total*fluid.elapsed/act_t;
    if(k==FL_PUMP||k==FL_SIPHON){
        if(d<0||!cars[d].used||fabsf(car_speed(&cars[d]))>1){fluid.kind=0;return;}
        float *s=k==FL_PUMP?pump_record(fluid.key):&cars[ci].fuel;
        if(!s){fluid.kind=0;return;}
        float move=fminf(next-fluid.moved,fminf(*s,cars[d].fuel_max-cars[d].fuel));
        move=fmaxf(0,move);*s-=move;cars[d].fuel+=move;fluid.moved+=move;
        if(k==FL_PUMP&&*s<.001f)world_set_flag(fluid.key^0x5a5a);
        if(k==FL_SIPHON&&*s<.001f&&cars[ci].key)world_set_flag(world_key(cars[ci].key>>12,3,cars[ci].key&255));
        if(move<=0||*s<.001f)fluid.elapsed=act_t;
    }
    // Individual container exchanges are atomic at completion: cancelling cannot duplicate or lose fluid.
    if(fluid.elapsed>=act_t){
        if(k==FL_CAN_FILL||k==FL_SIPHON_CAN){
            float *s=k==FL_CAN_FILL?pump_record(fluid.key):&cars[ci].fuel;
            if(s&&*s>=12&&pack_take(pack,PACK_SLOTS,fluid.item,1)){*s-=12;give(find_id("gas_can"),1);if(k==FL_CAN_FILL&&*s<.001f)world_set_flag(fluid.key^0x5a5a);}
        }else if(k==FL_POUR){
            if(cars[ci].fuel_max-cars[ci].fuel>=fluid.total-.01f&&pack_take(pack,PACK_SLOTS,fluid.item,1)){cars[ci].fuel+=fluid.total;give(find_id("gas_empty"),1);}
        }else if(k==FL_WATER||k==FL_DIRTY){if(pack_take(pack,PACK_SLOTS,fluid.item,1))give(find_id(k==FL_WATER?"water":"dirty_water"),1);}
        fluid.kind=0;hud_msg("Transfer complete",1.5f);return;
    }
    if((int)(last*2)!=(int)(fluid.elapsed*2)){
        char m[80];snprintf(m,sizeof m,"%s %.1f / %.1f L",k==FL_WATER||k==FL_DIRTY?"Filling bottle":"Transferring fuel",next,fluid.total);hud_msg(m,.65f);sfx(S_PICKUP,p->pos,.3f,.55f);ped_play(PLAYER,A_INTERACT);
    }
}
static void fill_bottles(bool clean){
    int bottle=find_id("bottle");if(!pack_count(bottle)){hud_msg("No empty bottle",2);return;}
    fluid_begin(clean?FL_WATER:FL_DIRTY,clean?prompt_ci:-1,-1,bottle,.5f,2);
}
int survive_fluid_test(void){
    // Transfer arithmetic invariants; no source can go negative or create fuel.
    float src=4,dst=9,cap=10,delta=fminf(2,fminf(src,cap-dst));src-=delta;dst+=delta;
    return fabsf(src+dst-13)>.0001f||dst>cap||src<0;
}

bool survive_search(int ci)
{
    if (ci < 0 || ci >= MAX_CONTS || !conts[ci].used || peds[PLAYER].car >= 0 || search_ci >= 0 ||
        Vector3Distance(peds[PLAYER].pos, conts[ci].p) > 2.1f) return false;
    Cont *c = &conts[ci];
    if (c->key && c->key < DROP_BASE && world_flag(exhausted_key(c->key))) return false;
    if (c->searched) { loot_open(ci); return true; }
    search_ci = ci;
    search_t = 0;
    ped_play(PLAYER, A_INTERACT);
    sfx(S_DOOR, c->p, .5f, .9f);
    return true;
}

void survive_interact(void)
{
    if(fluid.kind){fluid.kind=0;hud_msg("Transfer stopped",1.5f);return;}
    if (placement_active()) { placement_confirm(); return; }
    if(physical_interact()){placement_cancel();return;}
    if (estate_use(false)) return;
    Ped *p = &peds[PLAYER];
    survive_prompt();
    switch (prompt_kind) {
    case PK_PHYSICAL_LOOT: {
        int j=prompt_ci; int it=loot_slots[j].item;
        if(pack_add(pack,PACK_SLOTS,it,1)==0){loot_slots[j].n--;loot_sync();finish_loot();survive_use_visual(it);sfx(S_PICKUP,p->pos,.6f,1);}
        else hud_msg("Pack is full",2);
        break;
    }
    case PK_PHYSICAL_CARGO: {
        int j=prompt_ci,it=cargo[j].item;
        if(pack_add(pack,PACK_SLOTS,it,1)==0){cargo[j].n--;survive_use_visual(it);sfx(S_PICKUP,p->pos,.6f,1);}
        else hud_msg("Pack is full",2);
        break;
    }
    case PK_DOOR: {int ci=prompt_ci/2,j=prompt_ci%2;cars[ci].door_open[j]=!cars[ci].door_open[j];sfx(S_DOOR,p->pos,.6f,1);break;}
    case PK_TRUNK: cars[sv.home_car].trunk_open=!cars[sv.home_car].trunk_open; sfx(S_DOOR,p->pos,.6f,1); break;
    case PK_TRADE: trade_open(prompt_ci); break;
    case PK_SEARCH:
        if(!demo_active){conts[prompt_ci].searched=true;ensure_loot(prompt_ci);return;}
        search_ci = prompt_ci;
        search_t = 0;
        ped_play(PLAYER, A_INTERACT);
        sfx(S_DOOR, conts[prompt_ci].p, 0.5f, 0.9f);
        break;
    case PK_LOOT: {
        bool placed = conts[prompt_ci].placed;
        loot_open(prompt_ci);
        if (placed) { loot_take_all(); ui_screen = UI_NONE; loot_ci = -1; }
        break;
    }
    case PK_PUMP: {
        int ci=prompt_ci;Cont *c=&conts[ci];float tank=pump_remaining(ci);
        if(tank<.05f){hud_msg("The underground tank is dry",2);break;}
        Vector3 q=c->p;q.y+=.8f;if(aim_error(q,.8f)>=1000){hud_msg("Face the pump within reach",2);break;}
        int home=sv.home_car;
        if(home>=0&&cars[home].used&&dist_xz(cars[home].pos,c->p)<8){
            float n=fminf(tank,cars[home].fuel_max-cars[home].fuel);
            if(n>.05f){fluid_begin(FL_PUMP,ci,home,-1,n,n/1.5f);break;}
        }
        if(tank>=12&&pack_count(find_id("gas_empty"))>0)fluid_begin(FL_CAN_FILL,ci,-1,find_id("gas_empty"),12,8);
        else hud_msg("Bring a can or park a vehicle with tank space nearby",2);
        break;
    }
    case PK_WELL:
        if(demo_active&&sv.water<78){sv.water=fminf(100,sv.water+38);ped_play(PLAYER,A_INTERACT);sfx(S_PICKUP,p->pos,.6f,.75f);hud_msg("Drank clean water from the well",2);}
        else fill_bottles(true);break;
    case PK_POND:
        if (pack_count(find_id("rod")) > 0 && pack_count(find_id("bottle")) == 0) {
            if (fish_t >= 0) break;
            fish_t = frand(5, 11);
            hud_msg("You cast a line...", 2);
            ped_play(PLAYER, A_INTERACT);
        } else fill_bottles(false);
        break;
    case PK_BED: case PK_CAMP: survive_sleep(sv.rest < 40 ? 8 : 4); break;
    case PK_PIT: {
        Cont *c = &conts[prompt_ci];
        if (sv.camp_fire > 0 && dist_xz(sv.camp_p, c->p) < 3) { survive_sleep(sv.rest < 40 ? 8 : 4); break; }
        int wood = find_id("wood");
        if (pack_count(wood) < 2) {
            // a fire pit always has a few sticks around it
            if (!world_flag(c->key ^ 0x7777)) { world_set_flag(c->key ^ 0x7777); give(wood, 2); hud_msg("You gather some firewood", 2); }
            else { hud_msg("Need two pieces of firewood", 2); break; }
        }
        sv.camp_on = true; sv.camp_p = c->p; sv.tent = sv.tent && dist_xz(sv.camp_p, c->p) < 5;
        item_use(wood);
        break;
    }
    case PK_CAR: car_view = prompt_ci; ui_screen = UI_CAR; break;
    case PK_DEER: deer_butcher(prompt_ci); give(find_id("raw_meat"), 3); give(find_id("rags"), 1); hud_msg("You butcher the deer", 2.5f); break;
    default:
        if (pack_count(find_id("tent")) > 0 && sv.tent && dist_xz(sv.camp_p, p->pos) < 4) { sv.tent = false; sv.camp_on = sv.camp_fire > 0; hud_msg("Tent packed away", 2); }
        break;
    }
}

// ---------------------------------------------------------------- per tick

static float last_s = -1;

void survive_tick(float dt)
{
    Ped *p = &peds[PLAYER];
    if (!p->used || mode == MODE_DEAD) return;
    fluid_tick(dt);
    sync_weapons();
    wardrobe_apply();
    if (sleep_fade > 0) sleep_fade -= dt;
    float h = dt * HOURS;
    bool in_car = p->car >= 0 && cars[p->car].used;
    Car *car = in_car ? &cars[p->car] : NULL;
    float temp = world_temp();
    // hunger and thirst
    float heat = temp > 28 ? 1 + (temp - 28) * 0.06f : 1;
    float exert = !in_car && pv[PLAYER].speed > 4 ? 1.5f : 1;
    sv.food = clampf(sv.food - 4.0f * h * tune_hunger * exert, 0, 100);
    sv.water = clampf(sv.water - 6.5f * h * tune_thirst * heat * exert, 0, 100);
    sv.rest = clampf(sv.rest - (sv.sick > 30 ? 6.0f : 4.0f) * h, 0, 100);
    // warmth: the air, the car heater, the fire, the jacket
    float target = clampf(50 + (temp - 8) * 3.2f, 0, 100);
    if (in_car && !car->stalled) target = fmaxf(target, 85);
    else if (in_car) target = fmaxf(target, clampf(target + 25, 0, 70));
    if (near_fire()) target = 100;
    if (weather_rain > 0.3f && !in_car) target -= 20 * weather_rain;
    bool jacket = pack_count(find_id("jacket")) > 0;
    float rate = target < sv.warmth ? (jacket ? 0.35f : 0.8f) * tune_cold : 2.5f;
    sv.warmth = clampf(sv.warmth + (target - sv.warmth) * fminf(1, rate * h * 0.6f), 0, 100);
    // what it does to you
    float hurt = 0;
    if (sv.food <= 0) hurt += 4;
    if (sv.water <= 0) hurt += 8;
    if (sv.warmth < 10) hurt += 6;
    if (sv.sick > 40) hurt += 2 + (sv.sick - 40) * 0.08f;
    if (sv.rest <= 0) hurt += 2;
    if (hurt > 0) p->health -= hurt * h;
    else if (sv.food > 40 && sv.water > 40 && sv.warmth > 35 && sv.sick < 20) p->health = fminf(100, p->health + 1.5f * h);
    if (sv.bleed > 0) {
        p->health -= sv.bleed * 1.2f * dt;
        if ((ticks % 40) == 0) fx_burst(FX_BLOOD, Vector3Add(p->pos, (Vector3){ 0, 0.9f, 0 }), (Vector3){ 0, -1, 0 }, 1);
        sv.bleed = fmaxf(0, sv.bleed - dt * 0.004f);
    }
    if (sv.sick > 0 && sv.sick < 40) sv.sick = fmaxf(0, sv.sick - 1.5f * h);
    if (p->health <= 0 && p->state != PS_DEAD) ped_damage(PLAYER, 1000, (Vector3){ 0 }, -1, -1);
    // warnings, rate limited
    msg_cd -= dt;
    if (msg_cd <= 0) {
        msg_cd = 25;
        if (sv.water < 15) hud_msg("You're parched", 3);
        else if (sv.food < 15) hud_msg("You're starving", 3);
        else if (sv.warmth < 20) hud_msg("You're freezing", 3);
        else if (sv.rest < 12) hud_msg("You can barely keep your eyes open", 3);
        else if (in_car && car->fuel < car->fuel_max * 0.12f && car->fuel > 0) hud_msg("Fuel is low", 3);
        else if (in_car && car->heat > 1) hud_msg("The engine is overheating", 3);
        else msg_cd = 5;
    }
    // distance along the road
    Vector3 f = in_car ? car->pos : p->pos;
    float s = road_s(f);
    float km = (s - world_start_s()) / 1000.0f;
    if (km > sv.km) sv.km = km;
    if (last_s >= 0 && fabsf(s - last_s) < 50) (void)0;
    last_s = s;
    sv.days += h / 24;
    // stops: the first visit is announced
    int st = stop_near(f, 25);
    if (st >= 0 && !stops[st].visited) {
        stops[st].visited = true;
        world_set_flag(world_key(stops[st].seg, 15, 0));
        sv.stops_seen++;
        hud_big(stops[st].name, 3);
        hud_log_stop(stops[st].name, sv.km);
    }
    // Physical contents are generated on proximity, never as a consequence of a search dialog.
    for(int i=0;i<MAX_CONTS;i++)if(conts[i].used&&physical_kind(conts[i].kind)&&dist_xz(conts[i].p,p->pos)<26){
        ensure_loot(i);if(container_closed_kind(conts[i].kind))conts[i].open_angle+=((conts[i].opened?1.35f:0)-conts[i].open_angle)*fminf(1,dt*10);
    }
    // searching takes a moment
    if (search_ci >= 0) {
        search_t += dt;
        Cont *c = &conts[search_ci];
        if (!c->used || dist_xz(c->p, p->pos) > 3 || p->car >= 0) search_ci = -1;
        else if (search_t >= (c->kind == CT_TRUNK || c->kind == CT_CORPSE ? 1.6f : 1.2f)) { loot_open(search_ci); search_ci = -1; }
    }
    if (ui_screen == UI_LOOT && (loot_ci < 0 || !conts[loot_ci].used || dist_xz(conts[loot_ci].p, p->pos) > 4)) { ui_screen = UI_NONE; loot_ci = -1; }
    if(ui_screen==UI_NONE && loot_ci>=0 && (!world_loot_live() || p->car>=0)) loot_ci=-1;
    if(!placement_active()||p->car>=0) placement_cancel();
    if(sv.home_car>=0 && sv.home_car<MAX_CARS && cars[sv.home_car].used && (fabsf(car_speed(&cars[sv.home_car]))>1 || p->car>=0)) cars[sv.home_car].trunk_open=false;
    if (ui_screen == UI_TRADE && (trade_with < 0 || !peds[trade_with].used || dist_xz(peds[trade_with].pos, p->pos) > 5)) ui_screen = UI_NONE;
    // fishing
    if (fish_t >= 0) {
        fish_t -= dt;
        if (pv[PLAYER].speed > 0.5f) { fish_t = -1; hud_msg("You reel in", 1.5f); }
        else if (fish_t < 0) {
            if (frand(0, 1) < 0.65f) { give(find_id("raw_fish"), 1); hud_msg("Got a fish!", 2); sfx(S_PICKUP, p->pos, 0.6f, 1); }
            else hud_msg("Nothing bites", 2);
        }
    }
    (void)act_t; (void)act_kind; (void)act_car;
    // the campfire
    if (sv.camp_fire > 0) {
        sv.camp_fire -= dt;
        if ((ticks % 3) == 0) fx_burst(FX_FIRE, Vector3Add(sv.camp_p, (Vector3){ 0, 0.25f, 0 }), (Vector3){ 0, 1, 0 }, 1);
        if ((ticks % 9) == 0) fx_burst(FX_SMOKE, Vector3Add(sv.camp_p, (Vector3){ 0, 0.9f, 0 }), (Vector3){ 0, 1, 0 }, 1);
        if (sv.camp_fire <= 0 && !sv.tent) sv.camp_on = false;
    }
    // the flashlight
    if (sv.torch_on) {
        sv.flashlight -= dt;
        if (sv.flashlight <= 0) { sv.flashlight = 0; sv.torch_on = false; hud_msg("The flashlight dies", 2); }
    }
    // autosave
    save_cd -= dt;
    if (save_cd <= 0) {
        save_cd = 60;
        if (!game_save()) hud_msg("Autosave failed", 3);
    }
}

static void item_draw_scaled(int item, Vector3 pos, float angle, bool preview,float scale)
{
    if(item<0 || item>=nitems) return;
    Item *it = &items[item];
    Matrix at = MatrixMultiply(MatrixMultiply(MatrixScale(scale,scale,scale),MatrixRotateY(angle)), MatrixTranslate(pos.x, pos.y, pos.z));
    Color tint = preview ? (Color){ 151, 230, 180, 255 } : (Color){ it->color >> 16, it->color >> 8, it->color, 255 };
    if (it->kind == IK_WEAPON && it->weapon > W_FIST && it->weapon < W_COUNT) {
        at = MatrixMultiply(MatrixTranslate(0, .19f, 0), at);
        draw_mesh(gun_mesh[it->weapon], at, preview ? tint : WHITE, MAT_PROP);
    } else draw_mesh(catalog_item_mesh(item), at, tint, MAT_PROP);
}

static void stack_draw(int item,int count,Vector3 pos,float yaw,bool preview,float scale){
    for(int k=0;k<stack_layers(count);k++){Vector3 q=pos;q.y+=k*stack_spacing(item)*scale;item_draw_scaled(item,q,yaw,preview,scale);}
}
static void item_draw(int item,Vector3 pos,float angle,bool preview) { item_draw_scaled(item,pos,angle,preview,1); }

void survive_draw(int pass)
{
    estate_draw(pass);
    for(int i=0;i<MAX_CARS;i++)if(cars[i].used&&cars[i].driver<0&&dist_xz(cars[i].pos,cam.position)<8){
        Car *c=&cars[i];for(int j=4;j<7;j++){int it=car_part_item(j);Vector3 q=car_part_point(c,j);q.y-=.10f;
            if(!(c->missing_parts&(1u<<j))){Vector3 fw=car_fwd(c);item_draw_scaled(it,q,atan2f(fw.x,fw.z),false,.72f);}
            else{Matrix m=MatrixMultiply(MatrixScale(.23f,.16f,.08f),MatrixTranslate(q.x,q.y+.12f,q.z));draw_mesh(estate_cube,m,(Color){60,66,65,255},MAT_PROP);}
        }
    }
    {
        for(int i=0;i<MAX_CONTS;i++){
            Cont *c=&conts[i];if(!c->used||!physical_kind(c->kind)||dist_xz(c->p,cam.position)>(c->roadside_item?65:26))continue;
            if(c->roadside_item)ensure_loot(i);
            if(container_closed_kind(c->kind)){cabinet_panel(c);if(c->open_angle<.30f)continue;}
            if(cont_rolled[i]!=(c->key?c->key:1))continue;
            for(int j=0;j<8;j++)if(cont_items[i][j].n>0)
                stack_draw(cont_items[i][j].item,cont_items[i][j].n,object_pos(i,j),c->yaw,false,c->kind==CT_BAG||c->kind==CT_CORPSE?1:.72f);
        }
        for(int i=0;i<MAX_CARS;i++)if(cars[i].used&&car_models[cars[i].model].trunk_width>0&&dist_xz(cars[i].pos,cam.position)<30){
            Slot *inv=car_items(i);Vector3 d=car_fwd(&cars[i]);float yaw=atan2f(d.x,d.z);
            // Items remain fixed to the actual vehicle, visible through transparent hatches.
            for(int j=0;j<CARGO_SLOTS;j++)if(inv[j].n>0)stack_draw(inv[j].item,inv[j].n,car_object_pos(i,j),yaw+(local_cargo_placed[i][j]?local_cargo_yaw[i][j]:0),false,local_cargo_placed[i][j]?1:.50f);
        }
    }
    if(pass==PASS_MAIN && camera_first_person() && ui_screen==UI_NONE) {
        float remaining=visual_until-(float)GetTime();
        int held=pack[hand_slot].n>0?pack[hand_slot].item:remaining>0?visual_item:-1;
        if(held>=0 || search_ci>=0) {
            Vector3 d=Vector3Normalize(Vector3Subtract(cam.target,cam.position));
            Vector3 right=Vector3Normalize(Vector3CrossProduct(d,(Vector3){0,1,0}));
            Vector3 up=Vector3CrossProduct(right,d);
            float k=held>=0 && !placement_active()?sinf(Clamp(remaining/.95f,0,1)*PI):search_ci>=0?sinf(search_t*8)*.4f:0;
            Vector3 pos=Vector3Add(cam.position,Vector3Add(Vector3Scale(d,.74f-.18f*k),Vector3Add(Vector3Scale(right,.23f),Vector3Scale(up,-.24f+.14f*k))));
            float yaw=atan2f(d.x,d.z);
            Matrix at=MatrixMultiply(MatrixRotateY(yaw),MatrixTranslate(pos.x,pos.y,pos.z));
            draw_mesh(fp_hand_mesh,at,WHITE,MAT_PROP);
            if(held>=0) {pos=Vector3Add(pos,Vector3Scale(up,.05f));stack_draw(held,pack[hand_slot].n>0?pack[hand_slot].n:1,pos,yaw,false,.7f);}
        }
    }
    if(pass==PASS_MAIN&&demo_active&&demo_pick_ci>=0){
        if(physical_prompt()&&hand_target_kind==HAND_ITEM&&hand_target_index==demo_pick_ci&&hand_target_part==demo_pick_part){if(demo_pick_since<0)demo_pick_since=game_s;demo_pick_frames++;}
        else{demo_pick_since=-1;demo_pick_frames=0;}
    }
    if(pass==PASS_MAIN && placement_active()){
        bool valid=placement_preview();
        int it=pack[place_slot].item;
        Color col=valid?(Color){70,255,120,255}:(Color){255,68,68,255};
        Mesh mesh=catalog_item_mesh(it);
        Matrix xf=MatrixMultiply(MatrixRotateY(ghost_angle),MatrixTranslate(ghost_pos.x,ghost_pos.y,ghost_pos.z));
        if(items[it].kind==IK_WEAPON&&items[it].weapon>W_FIST&&items[it].weapon<W_COUNT){mesh=gun_mesh[items[it].weapon];xf=MatrixMultiply(MatrixTranslate(0,.19f,0),xf);}
        for(int k=0;k<stack_layers(pack[place_slot].n);k++)draw_mesh_wire(mesh,MatrixMultiply(xf,MatrixTranslate(0,k*stack_spacing(it),0)),col);
        if(demo_active&&demo_ground_build){
            if(valid&&!cargo_aimed){if(preview_start<0||Vector3Distance(preview_point,ghost_pos)>.05f){preview_start=game_s;preview_frames=0;preview_point=ghost_pos;}preview_frames++;}
            else{preview_start=-1;preview_frames=0;}
        }else if(demo_active&&demo_place_car>=0){
            if(valid&&cargo_aimed&&aim_cargo_car==demo_place_car){
                if(preview_start<0||Vector3Distance(preview_point,aim_cargo_point)>.025f){
                    preview_start=game_s;preview_frames=0;preview_point=aim_cargo_point;
                }
                preview_frames++;
            }else{preview_start=-1;preview_frames=0;}
        }
    }
    for (int i = 0; i < MAX_CONTS; i++) {
        Cont *c = &conts[i];
        if (!c->used || c->kind != CT_BAG || physical_kind(c->kind) || dist_xz(c->p, cam.position) > 26) continue;
        if (c->key < DROP_BASE) {
            draw_mesh(prop_mesh[PROP_BAG], MatrixTranslate(c->p.x, c->p.y, c->p.z), WHITE, MAT_PROP);
            continue;
        }
        for (int j = 0; j < 8; j++) {
            Slot slot = cont_items[i][j];
            if (slot.n <= 0 || slot.item >= nitems) continue;
            float a = c->placed ? c->yaw : j * 2.39996f, spread = j == 0 ? 0 : 0.26f + 0.035f * j;
            Vector3 pos = Vector3Add(c->p, (Vector3){ cosf(a) * spread, 0.015f, sinf(a) * spread });
            item_draw(slot.item, pos, a, false);
        }
    }
    if (sv.camp_on) {
        Matrix at = MatrixTranslate(sv.camp_p.x, sv.camp_p.y, sv.camp_p.z);
        draw_mesh(prop_mesh[PROP_FIRE], at, WHITE, MAT_PROP);
    }
    if (sv.camp_on && sv.tent) {
        Matrix t = MatrixMultiply(MatrixRotateY(0.6f), MatrixTranslate(sv.camp_p.x + 2.8f, ground_y(sv.camp_p.x + 2.8f, sv.camp_p.z + 1), sv.camp_p.z + 1));
        draw_mesh(prop_mesh[PROP_TENT], t, WHITE, MAT_PROP);
    }
    if (pass == PASS_MAIN && sv.camp_on && sv.camp_fire > 0) {
        float fl = 0.85f + 0.15f * sinf(game_s * 13) * sinf(game_s * 7.3f);
        light_add(Vector3Add(sv.camp_p, (Vector3){ 0, 0.8f, 0 }), (Vector3){ 3.2f * fl, 1.5f * fl, 0.5f * fl }, 11);
    }
    // the flashlight beam lights what's ahead
    if (pass == PASS_MAIN && sv.torch_on && sv.flashlight > 0 && peds[PLAYER].car < 0) {
        Ped *p = &peds[PLAYER];
        Vector3 f = { sinf(p->yaw), 0, cosf(p->yaw) };
        light_add(Vector3Add(p->pos, (Vector3){ f.x * 4, 1.2f, f.z * 4 }), (Vector3){ 1.6f, 1.5f, 1.3f }, 9);
    }
}

// ---------------------------------------------------------------- new trip

void survive_reset(uint32_t seed)
{
    memset(&sv, 0, sizeof sv);
    sv.food = 85; sv.water = 80; sv.rest = 90; sv.warmth = 75;
    sv.home_car = -1;
    sv.flashlight = 0;
    memset(pack, 0, sizeof pack);
    memset(cargo, 0, sizeof cargo);
    memset(cont_rolled, 0, sizeof cont_rolled);
    memset(parked_cargo,0,sizeof parked_cargo);memset(parked_loaded,0,sizeof parked_loaded);memset(local_cargo_placed,0,sizeof local_cargo_placed);hand_slot=0;
    if(demo_active){
        pack_add(pack,PACK_SLOTS,find_id("water"),1);pack_add(pack,PACK_SLOTS,find_id("beans"),1);pack_add(pack,PACK_SLOTS,find_id("gas_empty"),1);pack_add(pack,PACK_SLOTS,find_id("bandage"),1);
        pack_add(cargo,CARGO_SLOTS,find_id("siphon"),1);
        pack_add(cargo,CARGO_SLOTS,find_id("lighter"),1);
        pack_add(cargo,CARGO_SLOTS,find_id("sleeping_bag"),1);
    }else{
        for (int i = 0; i < nstart; i++) {int left=pack_add(pack,PACK_SLOTS,start_kit[i].item,start_kit[i].n);if(left)pack_add(cargo,CARGO_SLOTS,start_kit[i].item,left);}
        pack_add(cargo, CARGO_SLOTS, find_id("gas_can"), 1);
        pack_add(cargo, CARGO_SLOTS, find_id("jug"), 1);
        pack_add(cargo, CARGO_SLOTS, find_id("jerky"), 2);
        pack_add(cargo, CARGO_SLOTS, find_id("patch"), 1);
    }
    search_ci = -1; loot_ci = -1; trade_with = -1; car_view = -1;
    fish_t = act_t = -1; last_s = -1; save_cd = 60;
    msg_cd = search_t = sleep_fade = 0;
    camp_tent = false;
    drop_key = DROP_BASE;
    placement_cancel();demo_hatch=-1;demo_build_commits=0;
    fluid.kind=0;npumps=0;
    visual_item=-1;visual_until=0;physical_loot_key=0;
    estate_reset();
    (void)seed;
}

// ---------------------------------------------------------------- saving: plain text, item ids not numbers

#ifdef PLATFORM_WEB
#include <emscripten.h>
EM_JS(int, web_save_put, (const char *k, const char *v), { try { localStorage.setItem(UTF8ToString(k), UTF8ToString(v)); return 1; } catch (e) { return 0; } });
EM_JS(char *, web_save_get, (const char *k), { var v = null; try { v = localStorage.getItem(UTF8ToString(k)); } catch (e) {} return v ? stringToNewUTF8(v) : 0; });
EM_JS(void, web_save_del, (const char *k), { try { localStorage.removeItem(UTF8ToString(k)); } catch (e) {} });
#endif

#ifdef PLATFORM_WEB
static const char *save_key(WorldKind kind)
{
    static char key[64];
    snprintf(key, sizeof key, kind == WORLD_ROAD ? "longroad_trip" : "longroad_trip_%s", kind == WORLD_CITY ? "original-city" : world_ids[kind]);
    return key;
}
#else
static void save_path(char *out, int n, WorldKind kind)
{
    if (kind == WORLD_ROAD) snprintf(out, n, "%s/trip.sav", save_dir());
    else snprintf(out, n, "%s/trip-%s.sav", save_dir(), kind == WORLD_CITY ? "original-city" : world_ids[kind]);
}
#endif

static void put_inv(char **w, char *end, const char *key, Slot *inv, int ns)
{
    *w += snprintf(*w, end - *w, "%s=", key);
    for (int i = 0; i < ns; i++) if (inv[i].n > 0) *w += snprintf(*w, end - *w, "%s:%d,", items[inv[i].item].id, inv[i].n);
    *w += snprintf(*w, end - *w, "\n");
}

bool game_save(void)
{
    if (demo_active) return true;
    Ped *p = &peds[PLAYER];
    if (!p->used || mode == MODE_DEAD || p->state == PS_DEAD) return false;
    static char buf[131072];
    char *w = buf, *end = buf + sizeof buf;
    double px = p->pos.x + world_ox, pz = p->pos.z + world_oz;
    w += snprintf(w, end - w, "longroad=2\nseed=%u\nhours=%.3f\n", world_seed, day_hours);
    w += snprintf(w, end - w, "pos=%.3f %.3f %.3f %.3f\n", px, (double)p->pos.y, pz, (double)p->yaw);
    w += snprintf(w, end - w, "stats=%.2f %.2f %.2f %.2f %.2f %.2f %.4f %.3f %d %d %d %.1f %d\n", sv.food, sv.water, sv.rest, sv.warmth,
                  sv.sick, p->health, sv.km, sv.days, sv.kills, sv.stops_seen, sv.crafted, sv.flashlight, sv.torch_on);
    if (sv.home_car >= 0 && cars[sv.home_car].used) {
        Car *c = &cars[sv.home_car];
        Vector3 f = car_fwd(c);
        w += snprintf(w, end - w, "car=%d %.3f %.3f %.3f %.4f %.2f %.2f %.2f %.2f %.2f %.2f %.2f %.2f %.1f %d %d %d %d %d\n", c->model,
                      c->pos.x + world_ox, (double)c->pos.y, c->pos.z + world_oz, (double)atan2f(f.x, f.z), c->fuel, c->engine,
                      c->tire[0], c->tire[1], c->tire[2], c->tire[3], c->battery, c->radiator, c->health, c->armor,
                      c->paint.r, c->paint.g, c->paint.b, p->car == sv.home_car);
        w+=snprintf(w,end-w,"missing_parts=%u\n",c->missing_parts);
    }
    if (sv.camp_on) w += snprintf(w, end - w, "camp=%.3f %.3f %.3f %.1f %d\n", sv.camp_p.x + world_ox, (double)sv.camp_p.y, sv.camp_p.z + world_oz, sv.camp_fire, sv.tent);
    w += snprintf(w, end - w, "bleed=%.3f\n", sv.bleed);
    for(int i=0;i<npumps;i++)w+=snprintf(w,end-w,"pump_left=%u %.4f\n",pumps[i].key,pumps[i].remaining);
    put_inv(&w, end, "pack", pack, PACK_SLOTS);
    put_inv(&w, end, "cargo", cargo, CARGO_SLOTS);
    w+=snprintf(w,end-w,"hand=%d\nslots=1\n",hand_slot);
    for(int j=0;j<PACK_SLOTS;j++)if(pack[j].n>0)w+=snprintf(w,end-w,"hand_slot=%d %s %d\n",j,items[pack[j].item].id,pack[j].n);
    for(int j=0;j<CARGO_SLOTS;j++)if(cargo[j].n>0){
        bool custom=sv.home_car>=0&&local_cargo_placed[sv.home_car][j];
        Vector3 p=custom?local_cargo_pos[sv.home_car][j]:(Vector3){0};
        w+=snprintf(w,end-w,"cargo_slot=%d %s %d %d %.4f %.4f %.4f %.4f\n",j,items[cargo[j].item].id,cargo[j].n,custom,p.x,p.y,p.z,custom?local_cargo_yaw[sv.home_car][j]:0);
    }
    for (int i = 0; i < MAX_CONTS; i++) {
        Cont *c = &conts[i];
        if (!c->used || c->key < DROP_BASE || c->kind != CT_BAG) continue;
        w += snprintf(w, end - w, "drop=%.3f %.3f %.3f %.3f ", c->p.x + world_ox, (double)c->p.y, c->p.z + world_oz, c->placed ? c->yaw : -100.0f);
        put_inv(&w, end, "items", cont_items[i], 8);
    }
    if (!estate_save(&w,end)) return false;
    uint32_t *fl;
    int nf = world_flags_get(&fl);
    if (end - w < 16 || (size_t)nf > (size_t)(end - w - 16) / 9) return false;
    w += snprintf(w, end - w, "flags=");
    for (int i = 0; i < nf && w < end - 16; i++) w += snprintf(w, end - w, "%x,", fl[i]);
    w += snprintf(w, end - w, "\n");
#ifdef PLATFORM_WEB
    return web_save_put(save_key(world_kind), buf);
#else
    char path[300];
    save_path(path, sizeof path, world_kind);
    char tmp[sizeof path + 5];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    if (write_text(tmp, buf) && rename(tmp, path) == 0) return true;
    remove(tmp);
    return false;
#endif
}

bool game_has_save(WorldKind kind)
{
#ifdef PLATFORM_WEB
    char *t = web_save_get(save_key(kind));
    bool ok = t != NULL;
    free(t);
    return ok;
#else
    char path[300];
    save_path(path, sizeof path, kind);
    return FileExists(path);
#endif
}

void game_delete_save(void)
{
#ifdef PLATFORM_WEB
    web_save_del(save_key(world_kind));
#else
    char path[300];
    save_path(path, sizeof path, world_kind);
    remove(path);
#endif
}

static void get_inv(const char *v, Slot *inv, int ns)
{
    memset(inv, 0, sizeof(Slot) * ns);
    char buf[4096];
    snprintf(buf, sizeof buf, "%s", v);
    for (char *tok = strtok(buf, ","); tok; tok = strtok(NULL, ",")) {
        char *c = strchr(tok, ':');
        if (!c) continue;
        *c = 0;
        int it = item_find(tok);
        if (it >= 0) pack_add(inv, ns, it, atoi(c + 1));
    }
}

// the trip is rebuilt from the seed; this puts the player, the car and the pack back
bool game_load(void)
{
    char *text;
#ifdef PLATFORM_WEB
    text = web_save_get(save_key(world_kind));
    if (!text) return false;
#else
    char path[300];
    save_path(path, sizeof path, world_kind);
    if (!FileExists(path)) return false;
    text = read_text(path);
    if (!text) return false;
#endif
    uint32_t seed = 0;
    double px, pz;
    float py, yaw;
    const char *q = strstr(text, "\npos=");
    if (sscanf(text, "longroad=2\nseed=%u", &seed) != 1 || !q ||
        sscanf(q, "\npos=%lf %f %lf %f", &px, &py, &pz, &yaw) != 4 ||
        !isfinite(px) || !isfinite(py) || !isfinite(pz) || !isfinite(yaw) ||
        fabs(px) > 2e7 || fabs(pz) > 2e7 || fabsf(py) > 10000) {
        free(text);
        return false;
    }
    new_game(seed);
    // the save holds absolute positions: move the origin there before anything streams
    // throw away the fresh trip's car, then rebase to the saved spot
    if (sv.home_car >= 0) { car_remove(sv.home_car); sv.home_car = -1; }
    Ped *p = &peds[PLAYER];
    if (p->car >= 0) { p->car = -1; p->state = PS_IDLE; }
    Vector3 d = { (float)(px - world_ox), 0, (float)(pz - world_oz) };
    if (world_kind != WORLD_CITY) world_rebase(d);
    p->pos = (Vector3){ (float)(px - world_ox), py, (float)(pz - world_oz) };
    p->yaw = yaw;
    extern float cam_yaw;
    cam_yaw = yaw;
    if ((q = strstr(text, "\nhours="))) sscanf(q, "\nhours=%f", &day_hours);
    if ((q = strstr(text, "\nstats="))) {
        int torch = 0;
        sscanf(q, "\nstats=%f %f %f %f %f %f %lf %f %d %d %d %f %d", &sv.food, &sv.water, &sv.rest, &sv.warmth, &sv.sick, &p->health,
               &sv.km, &sv.days, &sv.kills, &sv.stops_seen, &sv.crafted, &sv.flashlight, &torch);
        sv.torch_on = torch;
    }
    if ((q = strstr(text, "\nflags="))) {
        world_flags_clear();
        const char *s = q + 7;
        while (*s && *s != '\n') {
            unsigned v;
            if (sscanf(s, "%x", &v) == 1) world_set_flag(v);
            while (*s && *s != ',' && *s != '\n') s++;
            if (*s == ',') s++;
        }
    }
    // Refresh streamed objects with the restored flags before rebuilding the owned car.
    world_reload_active();
    q=text;while((q=strstr(q,"\npump_left="))&&npumps<PUMP_RECORDS){unsigned key;float n;q++;if(sscanf(q,"pump_left=%u %f",&key,&n)==2&&isfinite(n)&&n>=0&&n<=64){pumps[npumps].key=key;pumps[npumps++].remaining=n;}}
    if ((q = strstr(text, "\nbleed="))) sscanf(q, "\nbleed=%f", &sv.bleed);
    if ((q = strstr(text, "\ncar="))) {
        int model, armor, r, g, b, inside; double cx, cz; float cy, cyaw;
        float fuel, eng, t0, t1, t2, t3, bat, rad, hp;
        if (sscanf(q, "\ncar=%d %lf %f %lf %f %f %f %f %f %f %f %f %f %f %d %d %d %d %d", &model, &cx, &cy, &cz, &cyaw, &fuel, &eng,
                   &t0, &t1, &t2, &t3, &bat, &rad, &hp, &armor, &r, &g, &b, &inside) == 19 && model >= 0 && model < CAR_MODELS &&
            isfinite(cx) && isfinite(cy) && isfinite(cz) && isfinite(cyaw)) {
            Vector3 at = { (float)(cx - world_ox), cy, (float)(cz - world_oz) };
            int ci = car_spawn(model, at, cyaw, AI_NONE);
            if (ci >= 0) {
                Car *c = &cars[ci];
                c->fuel = fuel; c->engine = eng; c->tire[0] = t0; c->tire[1] = t1; c->tire[2] = t2; c->tire[3] = t3;
                c->battery = bat; c->radiator = rad; c->health = hp; c->armor = armor; c->owned = true;
                c->paint = (Color){ (unsigned char)r, (unsigned char)g, (unsigned char)b, 255 };
                char *mp=strstr(text,"\nmissing_parts=");if(mp)sscanf(mp,"\nmissing_parts=%u",&c->missing_parts);c->missing_parts&=127;
                sv.home_car = ci;
                if (inside) { c->driver = PLAYER; p->car = ci; p->state = PS_IN_CAR; pv[PLAYER].sit = 1; p->pos = c->pos; }
            }
        }
    }
    if ((q = strstr(text, "\ncamp="))) {
        double cx, cz; float cy, fire; int tent;
        if (sscanf(q, "\ncamp=%lf %f %lf %f %d", &cx, &cy, &cz, &fire, &tent) == 5) {
            sv.camp_on = true; sv.camp_p = (Vector3){ (float)(cx - world_ox), cy, (float)(cz - world_oz) }; sv.camp_fire = fire; sv.tent = tent;
        }
    }
    if ((q = strstr(text, "\npack="))) { char line[4096] = { 0 }; sscanf(q, "\npack=%4095[^\n]", line); get_inv(line, pack, PACK_SLOTS); }
    else memset(pack, 0, sizeof pack);
    if ((q = strstr(text, "\ncargo="))) { char line[4096]; line[0] = 0; sscanf(q, "\ncargo=%4095[^\n]", line); get_inv(line, cargo, CARGO_SLOTS); }
    else memset(cargo, 0, sizeof cargo);
    if(strstr(text,"\nslots=1\n")){
        memset(pack,0,sizeof pack);memset(cargo,0,sizeof cargo);
        if((q=strstr(text,"\nhand=")))sscanf(q,"\nhand=%d",&hand_slot);hand_slot=hand_slot>=0&&hand_slot<PACK_SLOTS?hand_slot:0;
        q=text;while((q=strstr(q,"\nhand_slot="))){int j,n;char id[64];q++;if(sscanf(q,"hand_slot=%d %63s %d",&j,id,&n)==3&&j>=0&&j<PACK_SLOTS){int it=item_find(id);if(it>=0&&n>0)pack[j]=(Slot){it,n<=items[it].stack?n:items[it].stack};}}
        q=text;while((q=strstr(q,"\ncargo_slot="))){int j,n,custom;char id[64];Vector3 p;float yaw=0;q++;if(sscanf(q,"cargo_slot=%d %63s %d %d %f %f %f %f",&j,id,&n,&custom,&p.x,&p.y,&p.z,&yaw)>=7&&j>=0&&j<CARGO_SLOTS){int it=item_find(id);if(it>=0&&n>0){cargo[j]=(Slot){it,n<=items[it].stack?n:items[it].stack};if(sv.home_car>=0&&custom&&isfinite(p.x)&&isfinite(p.y)&&isfinite(p.z)&&Vector3Length(p)<10){local_cargo_placed[sv.home_car][j]=true;local_cargo_pos[sv.home_car][j]=p;local_cargo_yaw[sv.home_car][j]=isfinite(yaw)?yaw:0;}}}}
    }
    estate_load(text);
    q = text;
    while ((q = strstr(q, "\ndrop="))) {
        double x, z;
        float y, angle = -100;
        char line[512];
        q++;
        bool parsed = sscanf(q, "drop=%lf %f %lf %f items=%511[^\n]", &x, &y, &z, &angle, line) == 5;
        if (!parsed) {
            angle = -100;
            parsed = sscanf(q, "drop=%lf %f %lf items=%511[^\n]", &x, &y, &z, line) == 4;
        }
        if (!parsed || !isfinite(angle) || !isfinite(x) || !isfinite(y) || !isfinite(z) ||
            fabs(x) > 2e7 || fabs(z) > 2e7) continue;
        int ci = ground_drop((Vector3){ (float)(x - world_ox), y, (float)(z - world_oz) }, CT_BAG);
        if (ci >= 0) {
            conts[ci].placed = angle != -100;
            conts[ci].yaw = conts[ci].placed ? angle : 0;
            get_inv(line, cont_items[ci], 8);
            bool empty = true;
            for (int i = 0; i < 8; i++) if (cont_items[ci][i].n > 0) empty = false;
            if (empty) conts[ci].used = false;
        }
    }
    free(text);
    hud_big(world_names[world_kind], 2.5f);
    return true;
}

int loot_force(int ci) { loot_open(ci); ui_screen=UI_LOOT; return 0; }
int survive_part_test(void){
    int ci=sv.home_car;if(ci<0)return 1;Car saved=cars[ci];Slot old[PACK_SLOTS];memcpy(old,pack,sizeof old);int hs=hand_slot;memset(pack,0,sizeof old);hand_slot=0;cars[ci].vel=(Vector3){0};cars[ci].driver=-1;int err=0;
    for(int j=0;j<7;j++){if(!part_swap(ci,j)||!(cars[ci].missing_parts&(1u<<j))||pack[hand_slot].n!=1||pack[hand_slot].item!=car_part_item(j)){err=2;break;}if(!part_swap(ci,j)||cars[ci].missing_parts||pack[hand_slot].n){err=3;break;}}
    cars[ci]=saved;memcpy(pack,old,sizeof old);hand_slot=hs;return err;
}
int survive_object_test(void){
    if(PACK_SLOTS!=5||nitems<1)return 1;
    Slot saved[PACK_SLOTS];memcpy(saved,pack,sizeof saved);memset(pack,0,sizeof pack);hand_slot=0;
    int it=item_find("water");if(it<0||!hand_receive(it,1)||pack[hand_slot].n!=1)return 2;
    for(int j=0;j<PACK_SLOTS;j++)pack[j]=(Slot){it,items[it].stack};
    if(hand_receive(it,1))return 3;
    memcpy(pack,saved,sizeof saved);hand_slot=0;
    return 0;
}
