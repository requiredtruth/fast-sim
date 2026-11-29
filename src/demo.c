// The demo drives the same controls and uses the same inventory rules as the player.
#include "ped.h"
#include "city.h"
#include <math.h>
#include <stddef.h>

extern float cam_yaw;
static float road_until, wait_until, stuck, reverse_until;
static float walk_best, walk_deadline;
static int stops_left, walking_to, city_lane;
static bool returning, at_shop_door;
static int startup_loot,load_slot,load_baseline,pick_baseline;
static float load_deadline,carry_until;
static bool initial_loading;
static unsigned load_mask;
static int batch_count;
static float pickup_hold,collect_deadline;
static int collect_target=-1;
static int recovery_effect, recovery_car;
static float recovery_retry, travel_deadline;
static Vector3 last_walk;
static Vector3 trail[128];
static int trail_n;
static const char *status;
static uint32_t tried[24];
static int ntried;

const char *demo_status(void) { return status ? status : "DEMO  /  GETTING READY"; }

void demo_reset(void)
{
    road_until = game_s + 7;
    wait_until = 0;
    stuck = reverse_until = 0;
    stops_left = 3;
    walking_to = city_lane = -1;
    returning = false;
    recovery_effect=-1;recovery_car=-1;recovery_retry=0;travel_deadline=0;
    at_shop_door = false;
    trail_n = 0;
    ntried = 0;
    walk_best = 1e9f;
    walk_deadline = 0;
    startup_loot=survive_demo_start_loot();load_slot=-1;load_baseline=0;pick_baseline=0;load_deadline=game_s+35;carry_until=0;initial_loading=startup_loot>=0;load_mask=0;batch_count=0;pickup_hold=0;collect_target=-1;collect_deadline=0;
    status = "DEMO  /  PREPARING SUPPLIES";
}

static float distance(Vector3 a, Vector3 b) { return hypotf(a.x - b.x, a.z - b.z); }
static float angle_delta(float a, float b) { return remainderf(a - b, 2 * PI); }

static bool use_slot(int effect)
{
    for (int i = 0; i < PACK_SLOTS; i++) {
        if (pack[i].n > 0 && items[pack[i].item].effect == effect) { int it=pack[i].item;hand_select(i);if(item_use(it)){survive_use_visual(it);return true;} }
    }
    // Supplies in a vehicle must be physically retrieved on foot, not used remotely.
    return false;
}

static bool supplies(Ped *p, Car *car)
{
    if (game_s < wait_until || sleeping() || survive_fluid_active()) return true;
    if ((sv.water < 66 && use_slot(E_DRINK)) ||
        (sv.food < 65 && use_slot(E_EAT)) ||
        ((sv.bleed > .01f || p->health < 67) && (use_slot(E_BANDAGE) || use_slot(E_HEAL))) ||
        (sv.sick > 25 && use_slot(E_CURE))) {
        status = "DEMO  /  USING SUPPLIES";
    } else if (car && ((car->fuel < car->fuel_max * .42f && use_slot(E_FUEL)) ||
        (car->engine < 78 && use_slot(E_ENGINE)) ||
        (car->battery < 50 && use_slot(E_BATTERY)) ||
        (car->radiator < 60 && use_slot(E_RADIATOR)))) {
        status = "DEMO  /  REFUELING OR REPAIRING";
    } else if (!car && sv.warmth < 57 && !sv.camp_fire && pack_count(item_find("wood")) >= 2 &&
               item_use(item_find("wood"))) {
        status = "DEMO  /  LIGHTING A CAMPFIRE";
    } else if (sv.rest < 43) {
        if (!car && !sv.tent && pack_count(item_find("tent"))) item_use(item_find("tent"));
        survive_sleep(7);
        status = "DEMO  /  RESTING";
    } else {
        int selected = -1;
        for (int i = 0; i < nrecipes; i++) {
            if (recipe_can(i)) { selected = i; break; }
        }
        if (selected < 0 || !recipe_make(selected)) return false;
        status = "DEMO  /  CRAFTING";
    }
    wait_until = game_s + (car ? .65f : 1.35f);
    return true;
}

static int nearest_aligned_lane(const Car *car)
{
    Vector3 f = car_fwd(car);
    float score = 160;
    int best = -1;
    for (int i = 0; i < nlanes; i++) {
        Lane *l = &lanes[i];
        if (l->len < .5f || l->nnext <= 0) continue;
        Vector3 d = Vector3Normalize(Vector3Subtract(l->b, l->a));
        float along = Vector3DotProduct(d, Vector3Subtract(car->pos, l->a));
        Vector3 p = Vector3Add(l->a, Vector3Scale(d, Clamp(along, 0, l->len)));
        float cost = distance(car->pos, p) + (1 - Vector3DotProduct(f, d)) * 14;
        if (cost < score) { best = i; score = cost; }
    }
    return best;
}

static Vector3 city_aim(const Car *car)
{
    if (city_lane < 0 || city_lane >= nlanes || distance(car->pos, lanes[city_lane].b) > lanes[city_lane].len + 22)
        city_lane = nearest_aligned_lane(car);
    if (city_lane < 0) return Vector3Add(car->pos, Vector3Scale(car_fwd(car), 10));
    Lane *l = &lanes[city_lane];
    for (int hops = 0; hops < 5 && distance(car->pos, l->b) < 7 && l->nnext > 0; hops++) {
        int next = l->next[rnd() % (uint32_t)l->nnext];
        if (next < 0 || next >= nlanes || next == city_lane) break;
        city_lane = next;
        l = &lanes[city_lane];
    }
    return l->b;
}

static Vector3 highway_aim(const Car *car)
{
    Vector3 d;
    float s = road_s(car->pos);
    Vector3 aim = road_at(s + 16, &d);
    return Vector3Add(aim, (Vector3){ -d.z * 1.85f, 0, d.x * 1.85f });
}

static int needed_part(const Car *c){return c->battery<=0?E_BATTERY:c->fuel<=0?E_FUEL:c->engine<12?E_ENGINE:-1;}
static int nearby_supplies(Vector3 from, float max_range)
{
    float best = max_range;
    int chosen = -1;
    for (int i = 0; i < MAX_CONTS; i++) {
        Cont *c = &conts[i];
        if (!c->used || c->kind == CT_TRADER || c->kind == CT_BENCH) continue;
        float range=distance(c->p,from);if(range>=best)continue;
        if(c->kind==CT_PUMP||c->kind==CT_WELL){if(!survive_source_available(i)||(recovery_effect>=0&&!(recovery_effect==E_FUEL&&c->kind==CT_PUMP)))continue;}
        else if(!survive_demo_has_item(i,recovery_effect))continue;
        bool used = false;
        for (int k = 0; k < ntried; k++) if (tried[k] == c->key) used = true;
        if (used) continue;
        float score = distance(c->p, from);
        if (world_kind == WORLD_CITY && c->kind != CT_BAG) score += 8;
        if (score < best) { best = score; chosen = i; }
    }
    return chosen;
}

static Input drive(Ped *p, Car *car)
{
    Input in = { 0 };
    bool servicing = supplies(p, car);
    if (car_kmh(car) < 2 && servicing) { in.held = BTN_JUMP; return in; }
    int part=needed_part(car);
    if(part>=0){
        if(fabsf(car_speed(car))>1.8f){in.held=BTN_JUMP;return in;}
        recovery_effect=part;recovery_car=p->car;recovery_retry=0;returning=false;walking_to=-1;stops_left=6;trail_n=0;ntried=0;
        status=part==E_BATTERY?"DEMO  /  DEAD BATTERY - EXITING TO FIND A SPARE":"DEMO  /  VEHICLE DISABLED - EXITING TO FIND PARTS";
        in.hit=BTN_ENTER;return in;
    }
    if (car->fuel < 7 && car_kmh(car) < 1) road_until = 0;
    bool stop = game_s >= road_until && nearby_supplies(car->pos, car->fuel < 8 ? 68 : 34) >= 0;
    if (stop) {
        if (fabsf(car_speed(car)) > 1.8f) { in.held = BTN_JUMP; return in; }
        in.hit = BTN_ENTER;
        status = "DEMO  /  STOPPING TO SCAVENGE";
        stops_left = 3;
        returning = false;
        walking_to = -1;
        trail_n = 0;
        walk_best = 1e9f;
        road_until = game_s + 36;
        return in;
    }
    if (!servicing) status = "DEMO  /  TRAVELING";
    Vector3 aim = world_kind == WORLD_CITY ? city_aim(car) : highway_aim(car);
    Vector3 d = Vector3Subtract(aim, car->pos), f = car_fwd(car);
    float err = angle_delta(atan2f(d.x, d.z), atan2f(f.x, f.z));
    float speed = fabsf(car_speed(car));
    float target_speed = (world_kind == WORLD_CITY ? 12 : 19) * (1 - fminf(.80f, fabsf(err) * .41f));
    if (speed < 1.2f) stuck += DT;
    else if (stuck > 0) stuck = fmaxf(0, stuck - DT * 2);
    if (stuck > 2.0f && reverse_until <= game_s) { reverse_until = game_s + 2.3f; stuck = 0; }
    if (reverse_until > game_s) {
        status = "DEMO  /  BACKING AWAY FROM AN OBSTACLE";
        in.my = -.65f;
        in.mx = err >= 0 ? .9f : -.9f;
        return in;
    }
    in.mx = Clamp(-err * 1.85f, -1, 1);
    in.my = Clamp((target_speed - speed) * .22f, -.8f, 1);
    return in;
}

static Input walk_to(Ped *p, Vector3 target)
{
    float yaw = atan2f(target.x - p->pos.x, target.z - p->pos.z);
    Vector3 eye = Vector3Add(p->pos, (Vector3){ 0, .75f, 0 });
    float obstruction = fminf(2.4f, distance(target, p->pos));
    Hit hit;
    static const float offsets[] = { 0, -0.65f, 0.65f, -1.25f, 1.25f, -1.9f, 1.9f };
    for (int i = 0; i < (int)(sizeof offsets / sizeof *offsets); i++) {
        float a = yaw + offsets[i];
        Vector3 dir = { sinf(a), 0, cosf(a) };
        if (world_ray(eye, dir, obstruction, &hit)) continue;
        float turn = angle_delta(a, cam_yaw);
        return (Input){ .mx = -sinf(turn)*.82f, .my = cosf(turn)*.82f, .lx = -turn*.12f };
    }
    return (Input){ .mx = .7f, .my = -.32f };
}

Input demo_control(void)
{
    Input in = { 0 };
    Ped *p = &peds[PLAYER];
    Car *car = p->car >= 0 && p->state == PS_IN_CAR ? &cars[p->car] : NULL;
    if (car) return drive(p, car);
    if (p->state == PS_ENTERING || p->state == PS_EXITING || p->state == PS_RAGDOLL) return in;
    if (search_ci >= 0) return in;
    if(survive_fluid_active()){status="DEMO  /  TRANSFERRING LIQUID - WAITING";return in;}
    if(survive_demo_pickups()>pick_baseline){
        pick_baseline=survive_demo_pickups();pickup_hold=game_s+.85f;
        if(recovery_effect<0){load_mask|=1u<<hand_slot;batch_count++;if(initial_loading||batch_count>=3){load_slot=hand_slot;carry_until=game_s+1.15f;load_baseline=survive_demo_placement_commits();load_deadline=game_s+40;}}
        startup_loot=-1;
    }
    if(game_s<pickup_hold){status="DEMO  /  HOLDING PICKED-UP ITEM";return in;}
    if(startup_loot>=0&&game_s<load_deadline&&conts[startup_loot].used){
        Vector3 q=conts[startup_loot].p;float d=distance(p->pos,q);status="DEMO  /  WALKING TO A LOOSE ITEM";
        if(d>1.35f)return walk_to(p,q);
        status="DEMO  /  LOOKING AT ITEM - PICK UP";survive_demo_collect(startup_loot,-1,&in);return in;
    }
    if(startup_loot>=0){startup_loot=-1;initial_loading=false;}
    if(load_slot>=0){
        if(survive_demo_placement_commits()>load_baseline||!pack[load_slot].n){
            if(!pack[load_slot].n)load_mask&=~(1u<<load_slot);
            load_slot=-1;for(int j=0;j<PACK_SLOTS;j++)if((load_mask&(1u<<j))&&pack[j].n){load_slot=j;break;}
            if(load_slot>=0){load_baseline=survive_demo_placement_commits();carry_until=game_s+.65f;return in;}
            initial_loading=false;batch_count=0;returning=true;wait_until=game_s+.65f;return in;
        }
        if(game_s<carry_until){status="DEMO  /  HOLDING PICKED-UP ITEM";return in;}
        int home=sv.home_car;
        if(home>=0&&cars[home].used&&game_s<load_deadline&&recovery_effect<0){
            Car *c=&cars[home];Vector3 rear=Vector3Transform((Vector3){0,0,-car_models[c->model].size.z*.5f-1.1f},car_matrix(c));
            if(distance(p->pos,rear)>.55f&&!placement_active()){status="DEMO  /  CARRYING ITEM TO TRUNK";return walk_to(p,rear);}
            if(survive_demo_store(home,load_slot,&in)){status=placement_active()?"DEMO  /  AIMING WIREFRAME - PLACE ITEM":"DEMO  /  OPENING HATCH";return in;}
        }
        placement_cancel();load_slot=-1;load_mask=0;batch_count=0;initial_loading=false;road_until=game_s+50;
    }
    if (recovery_effect>=0&&recovery_car>=0&&cars[recovery_car].used){
        Car *c=&cars[recovery_car];
        if(distance(p->pos,c->pos)<5 && needed_part(c)>=0 && use_slot(needed_part(c))){wait_until=game_s+1;status="DEMO  /  REPAIRING DISABLED VEHICLE";return in;}
        if(needed_part(c)<0){recovery_effect=-1;returning=true;}
    }
    if (!placement_active() && supplies(p, NULL)) return in;

    if (!returning) {
        int ci = nearby_supplies(p->pos, 56);
        if (ci >= 0 && stops_left > 0) {
            if (walking_to != ci) {
                walking_to = ci;
                walk_best = 1e9f;
                walk_deadline = game_s + 12;collect_target=-1;
                at_shop_door = false;
            }
            Cont *c = &conts[ci];
            Vector3 target = survive_demo_approach(ci), door;
            if (world_kind == WORLD_CITY && !at_shop_door && city_shop_door(ci, &door)) {
                if (distance(p->pos, door) < 1.1f) { at_shop_door = true; walk_best = 1e9f; }
                else target = door;
            }
            if (trail_n < 128 &&
                (trail_n == 0 || distance(trail[trail_n - 1], p->pos) > 1.8f)) trail[trail_n++] = p->pos;
            float d = distance(p->pos, target);
            if (d < walk_best - .6f) { walk_best = d; walk_deadline = game_s + 9; }
            status = "DEMO  /  SEARCHING FOR SUPPLIES";
            if (distance(p->pos,target) < .85f || walk_deadline < game_s) {
                if(distance(p->pos,target)<.85f){
                    if(collect_target!=ci){collect_target=ci;collect_deadline=game_s+7;}
                    if(game_s<collect_deadline&&(c->kind==CT_PUMP||c->kind==CT_WELL)){if(survive_demo_fluid(ci,&in)){status="DEMO  /  AIMING AT LIQUID SOURCE";return in;}}
                    else if(game_s<collect_deadline){int action=survive_demo_collect(ci,recovery_effect,&in);if(action){status=action==2?"DEMO  /  PICKING UP AN ITEM":"DEMO  /  OPENING OR AIMING AT AN ITEM";if(action==2){collect_deadline=game_s+7;if(recovery_effect>=0){returning=true;walking_to=-1;}}return in;}}
                }
                if (ntried == 24) ntried = 0;
                tried[ntried++] = c->key;
                stops_left--;
                walking_to = -1;
                return in;
            }
            return walk_to(p, target);
        }
        returning = true;
    }
    if(returning&&load_mask&&recovery_effect<0){for(int j=0;j<PACK_SLOTS;j++)if((load_mask&(1u<<j))&&pack[j].n){load_slot=j;load_baseline=survive_demo_placement_commits();load_deadline=game_s+40;carry_until=game_s+.6f;return in;}load_mask=0;batch_count=0;}
    int home = sv.home_car;
    if(home>=0&&cars[home].used&&needed_part(&cars[home])>=0){
        bool have=false;int effect=needed_part(&cars[home]);for(int j=0;j<PACK_SLOTS;j++)if(pack[j].n&&items[pack[j].item].effect==effect)have=true;
        if(!have){
            int replacement=-1;float best=45;for(int i=0;i<MAX_CARS;i++){Car *c=&cars[i];if(!c->used||i==home||c->driver>=0||c->ai==AI_WRECK||c->ai==AI_COP||needed_part(c)>=0)continue;float d=distance(p->pos,c->pos);if(d<best){best=d;replacement=i;}}
            if(replacement>=0){status="DEMO  /  FINDING A ROADWORTHY CAR";if(best<2.8f){if(car_claim(replacement)){recovery_effect=-1;recovery_car=-1;returning=true;}}else return walk_to(p,cars[replacement].pos);return in;}
            if(game_s>=recovery_retry){recovery_retry=game_s+12;ntried=0;stops_left=6;returning=false;}
            status="DEMO  /  NO WORKING CAR - CONTINUING ON FOOT";return walk_to(p,road_at(road_s(p->pos)+22,NULL));
        }
    }
    home=sv.home_car;
    if (home >= 0 && cars[home].used) {
        Car *c = &cars[home];
        status = "DEMO  /  RETURNING TO THE CAR";
        if(needed_part(c)<0&&recovery_effect<0&&game_s>=road_until-36){
            int full=0,store=-1;for(int j=0;j<PACK_SLOTS;j++)if(pack[j].n){full++;int e=items[pack[j].item].effect;if(e!=E_DRINK&&e!=E_EAT&&e!=E_BATTERY&&e!=E_FUEL&&e!=E_ENGINE&&e!=E_WEAPON)store=j;}
            if(full==PACK_SLOTS&&store>=0){load_mask|=1u<<store;load_slot=store;load_baseline=survive_demo_placement_commits();load_deadline=game_s+32;carry_until=game_s+.6f;return in;}
        }
        if (distance(p->pos, c->pos) < 3.0f) in.hit = BTN_ENTER;
        else if (trail_n > 0) {
            while (trail_n > 1 && distance(p->pos, trail[trail_n - 1]) < 1.5f) trail_n--;
            if (distance(p->pos, trail[trail_n - 1]) < 1.5f) trail_n = 0;
            in = walk_to(p, trail_n > 0 ? trail[trail_n - 1] : c->pos);
        } else in = walk_to(p, c->pos);
        return in;
    }
    int replacement = car_near(p->pos, 20);
    if (replacement >= 0 && cars[replacement].driver < 0 && needed_part(&cars[replacement])<0 && cars[replacement].ai!=AI_COP && car_claim(replacement)) return in;
    status = "DEMO  /  TRAVELING ON FOOT";
    return walk_to(p, road_at(road_s(p->pos) + 22, NULL));
}
