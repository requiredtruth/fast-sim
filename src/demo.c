// The demo drives the same controls and uses the same inventory rules as the player.
#include "ped.h"
#include "city.h"
#include "estate.h"
#include <math.h>
#include <stddef.h>
#include <string.h>
#include <stdint.h>
#include <float.h>

extern float cam_yaw,cam_pitch;
static float road_until, wait_until, stuck, reverse_until;
static float recovery_begin,recovery_cooldown,reverse_steer,drive_sample_at;
static int drive_attempts,blocked_car=-1;
static Vector3 drive_sample;
static float drive_last_progress;
static float maneuver_until,maneuver_steer,maneuver_direction,road_best_s;
static int maneuver_count;
static float maneuver_length,maneuver_travel,maneuver_moved_at,route_retry_at,progress_anchor;
static Vector3 maneuver_pos,maneuver_start;
static float maneuver_start_yaw;
static struct {double x,z;float yaw,steer,dir,until;} bad_turn[24];
static int bad_turn_next;
static bool escape_route;
static Vector3 escape_goal;
static bool merge_active;
static float merge_s;
static float walk_best, walk_deadline;
static int stops_left, walking_to, city_lane;
static bool returning, at_shop_door;
static int startup_loot,load_slot,load_baseline,pick_baseline;
static float load_deadline,carry_until;
static bool initial_loading;
static bool starter_sort, resume_loot, sort_due, sort_initial;
static float load_try_until,sort_try_until,care_until;
static int sort_variant,care_cell,care_item,care_stage,build_baseline;
static unsigned failed_load_mask;
static bool care_due,built_camp;
static uint64_t sort_skipped;
static bool sort_resume;
static bool initial_inspected;
static float sort_pause_until;
// A trip owns its belongings until every physical stack has been moved.
static int move_to=-1, move_cell=-1, move_slot=-1, move_variant;
static float move_retry, move_deadline, next_break, break_until, action_pause, next_weapon_check;
static bool smoking_break, weapon_check;
static double visit_x,visit_z;
static bool visit_active;
static int survival_need=-1, survival_cell=-1, survival_variant;
static float survival_retry, survival_search_at;
static uint32_t survival_bad[32];static int survival_bad_next;
static float rv_entry_until, hatch_close_until;
static Vector3 build_spot,build_stance;
static int sort_cell,sort_budget,meal_recipe,meal_stage,meal_retrieve,meal_item;
static float sort_until,meal_until,meal_ready,next_meal;
static Vector3 meal_spot;
static uint32_t resume_key;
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
// Trip memory uses stable world keys/absolute coordinates, not reused streaming indices.
#define MEM_LOOT 512
#define MEM_AREAS 64
static struct {uint32_t key;float until;} loot_memory[MEM_LOOT];
static struct {double x,z;float until;} area_memory[MEM_AREAS];
static int mem_loot_next,mem_area_next;
static bool in_vehicle_last,departing,scout_blocked;
static double depart_x,depart_z,scout_x,scout_z;
static float depart_until,scout_until,stop_until,depart_road_s;
// Keep travel meaningful even with a much denser shoulder loot distribution.
// Urgent survival/repair stops are exempt from this optional-stop spacing.
static const float rural_loot_spacing=300.f;
static const float foot_loot_radius=24.f;
static uint32_t parking_key;
static double parking_x,parking_z;
static float parking_deadline,parking_best,parking_progress_at;
static int parking_recoveries;
static uint32_t walking_key;
static bool remembered(uint32_t key){if(!key)return false;for(int i=0;i<MEM_LOOT;i++)if(loot_memory[i].key==key&&loot_memory[i].until>game_s)return true;return false;}
static void remember(uint32_t key,float seconds){if(!key)return;for(int i=0;i<MEM_LOOT;i++)if(loot_memory[i].key==key){loot_memory[i].until=game_s+seconds;return;}int i=mem_loot_next++%MEM_LOOT;loot_memory[i].key=key;loot_memory[i].until=game_s+seconds;}
static bool area_seen(Vector3 p){double x=p.x+world_ox,z=p.z+world_oz;for(int i=0;i<MEM_AREAS;i++)if(area_memory[i].until>game_s&&hypot(x-area_memory[i].x,z-area_memory[i].z)<22)return true;return false;}
static void remember_area(Vector3 p){int i=mem_area_next++%MEM_AREAS;area_memory[i].x=p.x+world_ox;area_memory[i].z=p.z+world_oz;area_memory[i].until=game_s+900;}
static float departure_distance(Vector3 p){return (float)hypot(p.x+world_ox-depart_x,p.z+world_oz-depart_z);}
static void nav_reset(void);
static bool nav_failed;
static int approach_variant;
static Vector3 approach_goal;
static bool approach_ready;
static int start_variant,return_variant,retreat_attempt,load_variant;
static float start_attempt_until,return_attempt_until,retreat_until;
static Vector3 retreat_goal;

const char *demo_status(void) { return status ? status : "DEMO  /  GETTING READY"; }

static bool resume_checkpoint;
void demo_reset(void)
{
    nav_reset();approach_variant=0;approach_ready=false;start_variant=return_variant=retreat_attempt=load_variant=0;start_attempt_until=game_s+7;return_attempt_until=retreat_until=0;
    memset(loot_memory,0,sizeof loot_memory);memset(area_memory,0,sizeof area_memory);mem_loot_next=mem_area_next=0;
    parking_key=0;parking_deadline=0;parking_best=1e9f;parking_progress_at=0;parking_recoveries=0;in_vehicle_last=departing=scout_blocked=false;depart_until=scout_until=stop_until=0;walking_key=0;
    road_until = game_s + 7;
    wait_until = 0;
    stuck = reverse_until = 0;recovery_begin=recovery_cooldown=drive_sample_at=0;drive_attempts=0;blocked_car=-1;drive_last_progress=game_s;maneuver_until=0;maneuver_count=0;road_best_s=-1e9f;merge_active=false;memset(bad_turn,0,sizeof bad_turn);bad_turn_next=0;escape_route=false;route_retry_at=0;progress_anchor=-1e9f;
    stops_left = 6;
    walking_to = city_lane = -1;
    returning = false;
    recovery_effect=-1;recovery_car=-1;recovery_retry=0;travel_deadline=0;
    at_shop_door = false;
    trail_n = 0;
    ntried = 0;
    walk_best = 1e9f;
    walk_deadline = 0;
    startup_loot=resume_checkpoint?-1:survive_demo_start_loot();load_slot=-1;load_baseline=survive_demo_placement_commits();pick_baseline=survive_demo_pickups();load_deadline=game_s+35;carry_until=0;initial_loading=startup_loot>=0;load_mask=0;batch_count=0;pickup_hold=0;collect_target=-1;collect_deadline=0;
    starter_sort=sv.home_car>=0&&cars[sv.home_car].model==CAR_RV;sort_initial=starter_sort;sort_due=false;resume_loot=false;sort_cell=-1;sort_budget=10;sort_until=game_s+65;meal_recipe=-1;meal_stage=0;meal_retrieve=-1;meal_item=-1;meal_until=meal_ready=0;next_meal=game_s+30;resume_key=0;
    load_try_until=sort_try_until=0;sort_variant=0;failed_load_mask=0;care_due=starter_sort;care_stage=0;care_cell=care_item=-1;built_camp=false;sort_skipped=0;sort_resume=false;rv_entry_until=hatch_close_until=0;initial_inspected=false;sort_pause_until=0;
    move_to=move_cell=move_slot=-1;move_variant=0;move_retry=move_deadline=0;next_break=game_s+65;break_until=action_pause=next_weapon_check=0;smoking_break=weapon_check=false;visit_active=false;survival_need=survival_cell=-1;survival_variant=0;survival_retry=survival_search_at=0;memset(survival_bad,0,sizeof survival_bad);survival_bad_next=0;
    if(resume_checkpoint){starter_sort=sort_initial=care_due=false;returning=true;wait_until=game_s+1.6f;status="DEMO / RECOVERED IN RV";}
    else status = "DEMO  /  PREPARING SUPPLIES";
}
void demo_recover(void){resume_checkpoint=true;demo_reset();resume_checkpoint=false;}

static float distance(Vector3 a, Vector3 b) { return hypotf(a.x - b.x, a.z - b.z); }
static float angle_delta(float a, float b) { return remainderf(a - b, 2 * PI); }

static bool meal_reserve(int it){const char *s=items[it].id;return (!strcmp(s,"shells")&&weapon_owned(W_SHOTGUN))||!strcmp(s,"cigs")|| !strcmp(s,"wood")||!strcmp(s,"lighter")||!strcmp(s,"matches")||!strcmp(s,"rice")||!strcmp(s,"beans")||!strcmp(s,"raw_meat")||!strcmp(s,"raw_fish")||!strcmp(s,"dirty_water");}
static int free_hands(void){int n=0;for(int j=0;j<PACK_SLOTS;j++)if(!pack[j].n)n++;return n;}
static bool essential_slot(int slot){
    if(!pack[slot].n)return false;Item *t=&items[pack[slot].item];
    if(t->effect!=E_DRINK&&t->effect!=E_EAT&&t->effect!=E_HEAL&&t->effect!=E_BANDAGE&&strcmp(t->id,"bottle"))return false;
    if(!strcmp(t->id,"bottle"))return true;
    for(int j=0;j<slot;j++)if(pack[j].n&&items[pack[j].item].effect==t->effect)return false;
    return true;
}
static unsigned stow_mask(void){unsigned m=0;for(int j=0;j<PACK_SLOTS;j++)if(pack[j].n&&!essential_slot(j))m|=1u<<j;return m;}
static int organize_next(unsigned mask){
    int best=-1;float score=-1;
    for(int j=0;j<PACK_SLOTS;j++)if((mask&(1u<<j))&&!(failed_load_mask&(1u<<j))&&pack[j].n&&!essential_slot(j)){
        Item *it=&items[pack[j].item];float priority=it->weight+(it->kind==IK_FUEL?3:0);
        if(priority>score){score=priority;best=j;}
    }return best;
}
static bool use_slot(int effect)
{
    for (int i = 0; i < PACK_SLOTS; i++) {
        if (pack[i].n > 0 && items[pack[i].item].effect == effect) { int it=pack[i].item;if(items[it].sick>.15f&&((effect==E_DRINK&&sv.water>12)||(effect==E_EAT&&sv.food>12)))continue;hand_select(i);if(item_use(it)){survive_use_visual(it);return true;} }
    }
    // Supplies in a vehicle must be physically retrieved on foot, not used remotely.
    return false;
}

static bool supplies(Ped *p, Car *car)
{
    if (game_s < wait_until || sleeping() || survive_fluid_active()) return true;
    if ((sv.water < 80 && use_slot(E_DRINK)) ||
        (sv.food < 75 && use_slot(E_EAT)) ||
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
    } else if (sv.rest < 43 && sv.water>35 && sv.food>25) {
        if(car&&fabsf(car_speed(car))>1.f)return false;
        if (!car && !sv.tent && pack_count(item_find("tent"))) item_use(item_find("tent"));
        // Never sleep through dehydration or while a vehicle is moving.
        float hours=fminf(4.f,fminf((sv.water-25)/3.5f,(sv.food-15)/2.2f));
        survive_sleep(fmaxf(1.f,hours));
        status = "DEMO  /  RESTING";
    } else {
        if(car||meal_stage||starter_sort)return false;
        int selected = -1;
        for (int i = 0; i < nrecipes; i++) {
            // Preserve firewood, food and equipment for intentional camp activities.
            if (!recipes[i].fire&&(!strcmp(recipes[i].id,"bandages")||!strcmp(recipes[i].id,"firstaid")||!strcmp(recipes[i].id,"patch_kit"))&&recipe_can(i)) { selected = i; break; }
        }
        if (selected < 0 || !recipe_make(selected)) return false;
        status = "DEMO  /  CRAFTING";
    }
    wait_until = game_s + (car ? .9f : frand(.65f,1.05f));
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
    float off=road_offset(car->pos.x,car->pos.z,NULL);
    if(fabsf(off)>5.8f&&!merge_active){merge_active=true;merge_s=s+18;}
    if(merge_active&&fabsf(off)<3.2f){merge_active=false;}
    if(merge_active&&s>merge_s-3)merge_s=s+15;
    if(escape_route){if(distance(car->pos,escape_goal)<4)escape_route=false;else return escape_goal;}
    Vector3 aim = road_at(merge_active?merge_s:s+13+fminf(15,fabsf(car_speed(car))*.85f), &d);
    return Vector3Add(aim, (Vector3){ -d.z * 1.85f, 0, d.x * 1.85f });
}

static int needed_part(const Car *c){return c->missing_parts&15?E_TIRE:c->battery<=0||c->missing_parts&16?E_BATTERY:c->engine<12||c->missing_parts&32?E_ENGINE:c->missing_parts&64?E_RADIATOR:c->fuel<=0?E_FUEL:-1;}
static int nearby_supplies(Vector3 from, float max_range,bool vehicle_search)
{
    float best = max_range;
    int chosen = -1;
    for (int i = 0; i < MAX_CONTS; i++) {
        Cont *c = &conts[i];
        if (!c->used || c->kind == CT_TRADER || c->kind == CT_BENCH || remembered(c->key)) continue;
        float range=distance(c->p,from);if(range>=max_range)continue;
        if(visit_active&&!vehicle_search&&peds[PLAYER].car<0&&recovery_effect<0){
            float limit=world_kind!=WORLD_CITY&&sv.home_car>=0&&cars[sv.home_car].used&&needed_part(&cars[sv.home_car])<0?foot_loot_radius:75.f;
            if(hypot(c->p.x+world_ox-visit_x,c->p.z+world_oz-visit_z)>limit)continue;
        }
        int want=recovery_effect>=0?recovery_effect:sv.bleed>.04f?E_BANDAGE:sv.water<55?E_DRINK:peds[PLAYER].health<45?E_HEAL:sv.food<48?E_EAT:-1;
        if(c->kind==CT_PUMP||c->kind==CT_WELL){if(!survive_source_available(i)||(want>=0&&!((want==E_FUEL&&c->kind==CT_PUMP)||(want==E_DRINK&&c->kind==CT_WELL))))continue;}
        else if(survive_demo_loot_score(i,want,peds[PLAYER].car<0)<0)continue;
        bool used = false;
        for (int k = 0; k < ntried; k++) if (tried[k] == c->key) used = true;
        if (used) continue;
        float score = distance(c->p, from);
        if(c->kind!=CT_PUMP&&c->kind!=CT_WELL)score-=fmaxf(0,survive_demo_loot_score(i,recovery_effect,peds[PLAYER].car<0))*.9f;
        if(recovery_effect<0&&area_seen(c->p))score+=3;
        if (world_kind == WORLD_CITY && c->kind != CT_BAG) score += 8;
        if (score < best || chosen<0) { best = score; chosen = i; }
    }
    return chosen;
}

static float drive_clearance(Car *car,float angle,float limit,bool reverse){
    const CarModel *m=&car_models[car->model];Vector3 forward=car_fwd(car);float heading=atan2f(forward.x,forward.z)+angle+(reverse?PI:0);
    Vector3 d={sinf(heading),0,cosf(heading)},side={cosf(heading),0,-sinf(heading)};
    float best=limit;float hl=m->size.z*.5f,hw=m->size.x*.5f;
    for(int k=-1;k<=1;k++){
        Vector3 o=Vector3Add(car->pos,Vector3Add(Vector3Scale(d,hl-.18f),Vector3Scale(side,k*hw*.86f)));o.y=ground_y(o.x,o.z)+.95f;
        for(float a=0;a<best;a+=5){Vector3 q=Vector3Add(o,Vector3Scale(d,a));q.y=ground_y(q.x,q.z)+.95f;
            float span=fminf(5,best-a);Vector3 end=Vector3Add(q,Vector3Scale(d,span));end.y=ground_y(end.x,end.z)+.95f;
            Vector3 ray=Vector3Subtract(end,q);float len=Vector3Length(ray);Hit hit;
            if(len>.01f&&world_ray(q,Vector3Scale(ray,1/len),len,&hit)){if(hit.n.y<.70f){best=fminf(best,a+hit.t);break;}}
        }
    }
    for(int j=0;j<MAX_CARS;j++)if(cars[j].used&&&cars[j]!=car){
        Car *other=&cars[j];const CarModel *om=&car_models[other->model];Vector3 off=Vector3Subtract(other->pos,car->pos);
        float along=Vector3DotProduct(off,d),lat=fabsf(Vector3DotProduct(off,side));
        Vector3 of=car_fwd(other);float dot=fabsf(Vector3DotProduct(of,d)),cross=fabsf(Vector3DotProduct(of,side));
        float ol=dot*om->size.z*.5f+cross*om->size.x*.5f,ow=cross*om->size.z*.5f+dot*om->size.x*.5f;
        if(along>0&&lat<hw+ow+.30f)best=fminf(best,fmaxf(0,along-hl-ol));
    }return best;
}
// Evaluate the *whole* RV footprint along low-speed turning arcs, not just
// a ray from the bumper. Pick a maneuver that improves road alignment.
static float vehicle_overlap(Vector3 p,float yaw,const Car *car,const WBox *boxes,int n){
    const CarModel *m=&car_models[car->model];float hl=m->size.z*.5f+.12f,hw=m->size.x*.5f+.12f;
    Vector3 u={sinf(yaw),0,cosf(yaw)},v={cosf(yaw),0,-sinf(yaw)};
    float gy=ground_y(p.x,p.z),pen=0;
    for(int k=0;k<n;k++){
        const WBox *q=&boxes[k];if(q->y1<gy+.23f||q->y0>gy+m->size.y+.1f)continue;
        Vector3 d=Vector3Subtract(q->c,p);
        float aa=fabsf(Vector3DotProduct(v,q->ax)),ab=fabsf(Vector3DotProduct(v,q->az)),ba=fabsf(Vector3DotProduct(u,q->ax)),bb=fabsf(Vector3DotProduct(u,q->az));
        float x=hw+q->hx*aa+q->hz*ab-fabsf(Vector3DotProduct(d,v));
        float z=hl+q->hx*ba+q->hz*bb-fabsf(Vector3DotProduct(d,u));
        float a=q->hx+hw*aa+hl*ba-fabsf(Vector3DotProduct(d,q->ax));
        float b=q->hz+hw*ab+hl*bb-fabsf(Vector3DotProduct(d,q->az));
        float t=fminf(fminf(x,z),fminf(a,b));if(t>0)pen+=t;
    }return pen;
}
// Approach a building at its entrance, not the container through its wall.
static Vector3 parking_access(int ci,Vector3 from){Vector3 q=conts[ci].p,door;bool inside=false;if(world_loot_room(ci,from,&door,&inside))q=door;return q;}
static bool parking_clear(const Car *car,Vector3 q,Vector3 d){
    WBox boxes[128];int n=world_obox(q,12,boxes,128);
    float yaw=atan2f(d.x,d.z);if(vehicle_overlap(q,yaw,car,boxes,n)>.01f||is_water(q.x,q.z))return false;
    const CarModel *m=&car_models[car->model];float y=ground_y(q.x,q.z);
    for(int k=-1;k<=1;k+=2){Vector3 t=Vector3Add(q,Vector3Scale(d,k*(m->size.z*.5f+1)));if(is_water(t.x,t.z)||fabsf(ground_y(t.x,t.z)-y)>1.1f)return false;}
    for(int j=0;j<MAX_CARS;j++)if(cars[j].used&&&cars[j]!=car&&distance(q,cars[j].pos)<.5f*(m->size.z+car_models[cars[j].model].size.z)+1.2f)return false;
    return true;
}
// Sample clear pull-offs on the correct side of the road. Favor proximity to
// the entrance/loot, but leave room to open doors and walk around the RV.
static bool plan_parking(const Car *car,Vector3 access,Vector3 *goal){
    float s=road_s(access),best=1e9f;bool found=false;
    Vector3 tangent,center=road_at(s,&tangent),side={-tangent.z,0,tangent.x};
    float off=Vector3DotProduct(Vector3Subtract(access,center),side);float sign=off<0?-1.f:1.f;
    const float offsets[]={0,-5,5,-10,10,-15,15};
    const float shoulders[]={5.0f,7.0f,9.0f,12.0f,15.0f,18.0f};
    for(int a=0;a<7;a++)for(int b=0;b<6;b++){
        Vector3 d,q=road_at(s+offsets[a],&d);float lateral=sign*shoulders[b];
        q=Vector3Add(q,(Vector3){-d.z*lateral,0,d.x*lateral});q.y=ground_y(q.x,q.z)+.5f;
        float walk=distance(q,access);if(walk<3.8f||walk>foot_loot_radius-2.f)continue;
        float score=walk+fabsf(offsets[a])*.15f+fmaxf(0,shoulders[b]-9.f)*.12f+distance(q,car->pos)*.025f;
        if(score>=best||!parking_clear(car,q,d))continue;best=score;*goal=q;found=true;
    }
    return found;
}
static float parking_speed(float remaining){return sqrtf(fmaxf(0,remaining-2.0f)*4.f);}
bool demo_parking_regression(void){
    if(sv.home_car<0||world_kind==WORLD_CITY)return false;Car *car=&cars[sv.home_car];
    for(int i=0;i<8;i++){Vector3 d,q=road_at(road_s(car->pos)+55+i*12,&d);q=Vector3Add(q,(Vector3){-d.z*10,0,d.x*10});Vector3 goal;
        if(plan_parking(car,q,&goal)&&distance(goal,q)<foot_loot_radius&&distance(car->pos,q)>35.f&&parking_speed(60)>parking_speed(10)&&parking_speed(2)==0)return true;}
    return false;
}
static int parking_container(void){for(int i=0;i<MAX_CONTS;i++)if(conts[i].used&&conts[i].key==parking_key)return i;return -1;}
static float turn_penalty(Vector3 p,float yaw,float steer,float dir){
    float cost=0;double x=p.x+world_ox,z=p.z+world_oz;
    for(int i=0;i<24;i++)if(bad_turn[i].until>game_s&&hypot(x-bad_turn[i].x,z-bad_turn[i].z)<2.4&&fabsf(angle_delta(yaw,bad_turn[i].yaw))<.65f&&fabsf(steer-bad_turn[i].steer)<.25f&&dir==bad_turn[i].dir)cost+=35;
    return cost;
}
static void remember_turn(Car *car){
    (void)car;int i=bad_turn_next++%24;
    bad_turn[i].x=maneuver_start.x+world_ox;bad_turn[i].z=maneuver_start.z+world_oz;bad_turn[i].yaw=maneuver_start_yaw;
    bad_turn[i].steer=maneuver_steer;bad_turn[i].dir=maneuver_direction;bad_turn[i].until=game_s+90;
}
typedef struct{Vector3 p;float yaw,pen,cost,first_steer,first_dir,first_length,score;} DriveNode;
static bool choose_maneuver(Car *car,Vector3 target,float *steer,float *direction,float *length){
    WBox boxes[256];int n=world_obox(car->pos,36,boxes,192);
    for(int i=0;i<MAX_CARS&&n<256;i++)if(cars[i].used&&&cars[i]!=car&&distance(car->pos,cars[i].pos)<36){
        Car *c=&cars[i];const CarModel *m=&car_models[c->model];Vector3 f=car_fwd(c);float a=atan2f(f.x,f.z);
        float gy=ground_y(c->pos.x,c->pos.z);boxes[n++]=(WBox){c->pos,m->size.x*.5f,m->size.z*.5f,gy,gy+m->size.y,{cosf(a),0,-sinf(a)},{sinf(a),0,cosf(a)}};
    }
    Vector3 f=car_fwd(car);float yaw=atan2f(f.x,f.z),start=vehicle_overlap(car->pos,yaw,car,boxes,n);
    const float turns[]={0,-.5f,.5f,-1,1};enum{BEAM=12};DriveNode beam[BEAM],next[BEAM];int nb=1;
    beam[0]=(DriveNode){.p=car->pos,.yaw=yaw,.pen=start};
    for(int depth=0;depth<3;depth++){
        int nn=0;
        for(int b=0;b<nb;b++)for(int d=0;d<2;d++)for(int k=0;k<5;k++)for(int l=0;l<2;l++){
            DriveNode a=beam[b];float dir=d?-1:1,st=turns[k],len=l?5.0f:2.5f;bool valid=true;
            if(depth==0){a.first_steer=st;a.first_dir=dir;a.first_length=len;a.cost+=turn_penalty(a.p,a.yaw,st,dir);}
            if(a.cost>=35)continue;
            float gy=ground_y(a.p.x,a.p.z);
            for(int step=0;step<(int)(len*2);step++){
                a.yaw-=st*dir*.5f*.23f;
                a.p.x+=sinf(a.yaw)*dir*.5f;a.p.z+=cosf(a.yaw)*dir*.5f;
                float pen=vehicle_overlap(a.p,a.yaw,car,boxes,n),y=ground_y(a.p.x,a.p.z);
                if(pen>a.pen+.025f||is_water(a.p.x,a.p.z)||fabsf(y-gy)>.35f){valid=false;break;}a.pen=pen;gy=y;
            }
            if(!valid)continue;
            float want=atan2f(target.x-a.p.x,target.z-a.p.z);
            a.cost+=len*.16f+(d?1.8f:0)+fabsf(st)*.25f;
            a.score=distance(a.p,target)+fabsf(angle_delta(want,a.yaw))*4+a.pen*40+a.cost;
            // Penalize a plan that returns to the original position.
            if(depth>0&&distance(a.p,car->pos)<1.6f)a.score+=12;
            int at=nn;while(at>0&&next[at-1].score>a.score)at--;
            if(at>=BEAM)continue;if(nn<BEAM)nn++;
            for(int t=nn-1;t>at;t--)next[t]=next[t-1];next[at]=a;
        }
        if(!nn){if(depth==0)return false;break;}
        memcpy(beam,next,nn*sizeof *beam);nb=nn;
    }
    *steer=beam[0].first_steer;*direction=beam[0].first_dir;*length=beam[0].first_length;return true;
}
static void alternate_exit(Car *car){
    if(world_kind==WORLD_CITY){city_lane=-1;return;}
    float s=road_s(car->pos);Vector3 d;
    // Alternate merge points ahead AND behind, rather than making the same
    // three-point turn toward an obstructed forward target.
    const float offsets[]={-24,32,-45,55,-70,85};
    float at=s+offsets[maneuver_count%6];Vector3 q=road_at(at,&d);
    escape_goal=Vector3Add(q,(Vector3){-d.z*1.85f,0,d.x*1.85f});
    escape_route=true;merge_active=true;merge_s=at;
}

static Input drive(Ped *p, Car *car)
{
    Input in = { 0 };
    if(blocked_car!=p->car){blocked_car=p->car;drive_attempts=0;recovery_begin=reverse_until=0;recovery_cooldown=0;drive_sample=car->pos;drive_sample_at=game_s;drive_last_progress=game_s;maneuver_until=0;maneuver_count=0;road_best_s=road_s(car->pos);progress_anchor=road_best_s;merge_active=false;escape_route=false;route_retry_at=0;memset(bad_turn,0,sizeof bad_turn);}
    bool servicing = supplies(p, car);
    if (car_kmh(car) < 2 && servicing) { in.held = BTN_JUMP; return in; }
    int part=needed_part(car);
    if(part>=0){
        if(fabsf(car_speed(car))>1.8f){in.held=BTN_JUMP;return in;}
        recovery_effect=part;recovery_car=p->car;recovery_retry=0;returning=false;walking_to=-1;walking_key=0;stops_left=6;trail_n=0;ntried=0;stop_until=game_s+100;
        status=part==E_BATTERY?"DEMO  /  DEAD BATTERY - EXITING TO FIND A SPARE":"DEMO  /  VEHICLE DISABLED - EXITING TO FIND PARTS";
        in.hit=BTN_ENTER;return in;
    }
    if (car->fuel < 7 && car_kmh(car) < 1) road_until = 0;
    if(departing&&game_s>=depart_until){
        bool clear_departure=world_kind==WORLD_CITY?departure_distance(car->pos)>45.f:
            road_s(car->pos)-depart_road_s>=rural_loot_spacing;
        if(clear_departure)departing=false;
    }
    bool urgent=car->fuel<8||sv.water<55||sv.food<48||sv.bleed>.04f||p->health<45;
    bool cargo_stop=false;
    if(urgent&&sv.home_car==p->car&&game_s>=survival_retry&&(sv.water<55||sv.food<48)){for(int j=0;j<CARGO_SLOTS;j++)if(cargo[j].n&&((sv.water<55&&items[cargo[j].item].effect==E_DRINK)||(sv.food<48&&items[cargo[j].item].effect==E_EAT)))cargo_stop=true;}
    int candidate=parking_key?parking_container():-1;
    if(candidate<0){parking_key=0;parking_deadline=0;candidate=(!departing||urgent)&&(urgent||game_s>=road_until)?nearby_supplies(car->pos,urgent?100:70,true):-1;}
    bool approaching=false,stop=cargo_stop;Vector3 park={0};
    if(candidate>=0&&!cargo_stop){
        if(world_kind==WORLD_CITY)stop=true;
        else{
            Vector3 access=parking_access(candidate,car->pos);
            if(!parking_key||parking_deadline<=0){
                if(plan_parking(car,access,&park)){
                    parking_key=conts[candidate].key;parking_x=park.x+world_ox;parking_z=park.z+world_oz;parking_deadline=game_s+48;parking_best=distance(car->pos,park);parking_progress_at=game_s;parking_recoveries=0;
                    merge_active=false;escape_route=false;route_retry_at=0;maneuver_until=0;drive_last_progress=game_s;stuck=0;
                }else if(urgent&&distance(car->pos,access)<foot_loot_radius)stop=true;
                else{remember(conts[candidate].key,60);parking_key=0;parking_deadline=0;}
            }
            if(parking_key&&parking_deadline>0){
                park=(Vector3){(float)(parking_x-world_ox),0,(float)(parking_z-world_oz)};
                float remaining=distance(car->pos,park),walk=distance(car->pos,access);
                if(remaining<parking_best-.65f){parking_best=remaining;parking_progress_at=game_s;parking_recoveries=0;}
                if(remaining<3.2f&&walk<foot_loot_radius){stop=true;merge_active=false;}
                else if(game_s>=parking_deadline||game_s-parking_progress_at>14.f||parking_recoveries>=4){
                    if(walk<foot_loot_radius&&fabsf(car_speed(car))<1.f){stop=true;merge_active=false;}
                    else{remember(parking_key,120);parking_key=0;parking_deadline=0;maneuver_until=0;stuck=0;drive_last_progress=game_s;recovery_cooldown=game_s+1.5f;road_until=game_s+3.f;}
                }else approaching=true;
            }
        }
    }
    if (stop&&(cargo_stop||maneuver_until<=game_s)&&(!merge_active||cargo_stop)) {
        // Park fully before climbing out; use the service brake on approach.
        if (fabsf(car_speed(car)) > .55f) { in.held = BTN_JUMP; return in; }
        parking_key=0;parking_deadline=0;maneuver_until=0;
        in.held=BTN_JUMP;in.hit = BTN_ENTER;
        status = "DEMO  /  PARKED NEAR SUPPLIES";
        stops_left = MAX_CONTS;ntried=0;visit_x=car->pos.x+world_ox;visit_z=car->pos.z+world_oz;visit_active=true;
        returning = false;
        walking_to = -1;
        trail_n = 0;
        walk_best = 1e9f;
        road_until = game_s + 6;stop_until=game_s+600;walking_key=0;resume_loot=false;sort_budget=CARGO_SLOTS;sort_due=true;care_due=true;failed_load_mask=0;remember_area(car->pos);
        return in;
    }
    if (!servicing) status = approaching?"DEMO  /  DRIVING TO SUPPLIES":"DEMO  /  TRAVELING";
    Vector3 aim = world_kind == WORLD_CITY ? city_aim(car) : highway_aim(car);
    if(approaching){
        merge_active=false;escape_route=false;
        float delta=road_s(park)-road_s(car->pos);
        // Stay on the highway until close enough to pull off progressively.
        if(delta>32.f){Vector3 d;aim=road_at(road_s(car->pos)+fminf(22.f,delta-12.f),&d);aim=Vector3Add(aim,(Vector3){-d.z*1.85f,0,d.x*1.85f});}
        else aim=park;
    }
    Vector3 d = Vector3Subtract(aim, car->pos), f = car_fwd(car);
    float err = angle_delta(atan2f(d.x, d.z), atan2f(f.x, f.z));
    float speed = fabsf(car_speed(car));
    float target_speed = (world_kind == WORLD_CITY ? 10.5f : 19.0f) * (1 - fminf(.84f, fabsf(err)*.55f));
    if(merge_active)target_speed=fminf(target_speed,4.0f);
    if(approaching){float remaining=distance(car->pos,park);target_speed=fminf(target_speed,parking_speed(remaining));if(remaining<32.f)target_speed=fminf(target_speed,5.f);if(fabsf(err)>1.55f)target_speed=0;else if(fabsf(err)>1.0f)target_speed=fminf(target_speed,2.0f);}
    float signed_speed=car_speed(car);
    float front=drive_clearance(car,0,65,false);
    if(merge_active||fabsf(err)>.35f)front=fminf(front,drive_clearance(car,Clamp(err,-.65f,.65f),12,false));
    // Stopping distance plus reaction clearance. Brake before a collision.
    target_speed=fminf(target_speed,sqrtf(fmaxf(0,front-3.0f)*7.0f));
    if(front<4.5f)target_speed=fminf(target_speed,2.0f);
    if(game_s-drive_sample_at>=.6f){
        float s=road_s(car->pos);if(approaching?game_s-parking_progress_at<1.2f:(world_kind==WORLD_CITY?distance(car->pos,drive_sample)>2.0f:s>road_best_s+2.0f)){drive_last_progress=game_s;road_best_s=s;}
        if(!approaching&&(world_kind==WORLD_CITY?distance(car->pos,drive_sample)>3.0f:s>progress_anchor+12)&&signed_speed>2.5f&&front>7){drive_attempts=0;maneuver_count=0;progress_anchor=s;escape_route=false;}
        drive_sample=car->pos;drive_sample_at=game_s;
    }
    if(maneuver_until>0){
        float moved=distance(car->pos,maneuver_pos);maneuver_travel+=moved;maneuver_pos=car->pos;
        if(moved>.018f)maneuver_moved_at=game_s;
        float clearance=drive_clearance(car,0,5,maneuver_direction<0);
        bool blocked=clearance<.40f||game_s-maneuver_moved_at>1.45f;
        if(blocked||game_s>=maneuver_until||maneuver_travel>=maneuver_length){
            if(blocked||maneuver_travel<maneuver_length*.60f||(approaching&&distance(car->pos,park)>=distance(maneuver_start,park)-.5f))remember_turn(car);
            maneuver_until=0;recovery_cooldown=game_s+.35f;in.held=BTN_JUMP;return in;
        }
        status=maneuver_direction<0?"DEMO  /  REVERSING ALONG CLEAR PATH":"DEMO  /  FOLLOWING PLANNED EXIT";
        // Reverse must keep negative throttle even at target speed; positive
        // throttle while rolling backward brakes and caused oscillating turns.
        in.mx=maneuver_steer;
        if(maneuver_direction<0)in.my=signed_speed>-2.8f?-.60f:-.15f;
        else in.my=signed_speed<3.8f?.68f:0;
        return in;
    }
    if(game_s<route_retry_at){in.held=BTN_JUMP;status="DEMO  /  WAITING FOR A CLEAR ROUTE";return in;}
    // A clear, forward-facing route needs throttle, not an escape maneuver.
    bool clear_forward=front>7.f&&fabsf(err)<1.15f&&target_speed>1.2f;
    if(clear_forward&&signed_speed>=-.4f){stuck=0;}
    else if(speed<1.0f&&(front<4.5f||fabsf(err)>1.15f||game_s-drive_last_progress>3.5f))stuck+=DT;
    else stuck=fmaxf(0,stuck-DT*2);
    if(!clear_forward&&game_s>=recovery_cooldown&&(stuck>1.0f||((merge_active||front<7)&&speed<2.5f&&game_s-drive_last_progress>3))){
        stuck=0;float st=0,sg=1,len=0;
        if(approaching)parking_recoveries++;
        if(!approaching&&maneuver_count>0&&maneuver_count%3==0){alternate_exit(car);aim=world_kind==WORLD_CITY?city_aim(car):highway_aim(car);}
        if(choose_maneuver(car,aim,&st,&sg,&len)){
            maneuver_steer=st;maneuver_direction=sg;maneuver_length=len;maneuver_travel=0;maneuver_pos=maneuver_start=car->pos;Vector3 mf=car_fwd(car);maneuver_start_yaw=atan2f(mf.x,mf.z);maneuver_moved_at=game_s;
            maneuver_until=game_s+fminf(5.5f,1.8f+len/1.2f);maneuver_count++;
            in.mx=st;in.my=sg<0?-.60f:.68f;return in;
        }
        maneuver_count++;if(!approaching)alternate_exit(car);recovery_cooldown=game_s+.8f;
        // If every swept path is blocked, wait for traffic or changing scene,
        // never loop identical steering at a standstill.
        route_retry_at=game_s+fminf(4,1+maneuver_count*.25f);in.held=BTN_JUMP;status="DEMO  /  REPLANNING AROUND OBSTACLES";return in;
    }
    float steer=Clamp(-err*1.35f,-.8f,.8f);
    if(front<5.0f&&speed<3){
        float l=drive_clearance(car,-.32f,8,false),rr=drive_clearance(car,.32f,8,false);
        if(fmaxf(l,rr)>front+1.5f){steer=l>rr?.55f:-.55f;target_speed=fminf(2.2f,fmaxf(l,rr)*.4f);}
    }
    in.mx=steer;
    if(target_speed<.6f&&speed<.8f){in.held=BTN_JUMP;return in;}
    // Service brake at speed; handbrake is for parking, not speed control.
    in.my=Clamp((target_speed-signed_speed)*.24f,-.85f,.95f);
    if(signed_speed<.7f&&in.my<0)in.my=0;
    return in;
}

// Local, clearance-aware A*: lazily sample the exact same body collision
// queries that the pedestrian uses. No camera-ray-only dodging or random
// strafing through blocked objects. Fixed memory, suitable for Android.
#define NAV_W 97
#define NAV_N (NAV_W*NAV_W)
#define NAV_STEP .50f
#define NAV_CLEAR .46f
static struct {
    Vector3 origin,goal,way[NAV_N],progress_pos;
    int count,next,heap_n,expansions;
    float retry,progress_at;
    uint8_t cells[NAV_N],closed[NAV_N];
    float cost[NAV_N],score[NAV_N];
    int parent[NAV_N],heap[NAV_N],index[NAV_N];
    bool active;
    float radius;
    int failures;
    Vector3 escape;
    float escape_until;
} nav;
static void nav_reset(void){nav.active=false;nav.count=nav.next=0;nav.retry=0;nav_failed=false;nav.progress_at=game_s;nav.radius=NAV_CLEAR;nav.failures=0;nav.escape_until=0;}
static Vector3 nav_ground(Vector3 p){p.y=ground_y(p.x,p.z);return p;}
float demo_nav_penetration(Vector3 p,float radius){
    Vector3 q=p;float sum=0;
    for(int i=0;i<2;i++){
        Vector3 a=q;world_push(&q,radius,1.75f);sum+=distance(a,q);
        a=q;cars_push(&q,radius);sum+=distance(a,q);
    }return sum;
}
bool demo_nav_clear(Vector3 p,float radius){p=nav_ground(p);return demo_nav_penetration(p,radius)<.001f&&!is_water(p.x,p.z);}
static bool nav_segment(Vector3 a,Vector3 b){
    float n=distance(a,b);int steps=(int)ceilf(n/.22f);if(steps<1)steps=1;
    float y=ground_y(a.x,a.z);
    for(int k=1;k<=steps;k++){
        Vector3 p=nav_ground(Vector3Lerp(a,b,(float)k/steps));
        if(fabsf(p.y-y)>.38f||!demo_nav_clear(p,nav.radius))return false;
        y=p.y;
    }return true;
}
static Vector3 nav_point(int i){return nav_ground((Vector3){nav.origin.x+(i%NAV_W)*NAV_STEP,0,nav.origin.z+(i/NAV_W)*NAV_STEP});}
static bool nav_cell(int i){
    if(!nav.cells[i])nav.cells[i]=demo_nav_clear(nav_point(i),nav.radius)?1:2;
    return nav.cells[i]==1;
}
static void nav_swap(int a,int b){int t=nav.heap[a];nav.heap[a]=nav.heap[b];nav.heap[b]=t;nav.index[nav.heap[a]]=a;nav.index[nav.heap[b]]=b;}
static void nav_up(int k){while(k>0){int p=(k-1)/2;if(nav.score[nav.heap[p]]<=nav.score[nav.heap[k]])break;nav_swap(p,k);k=p;}}
static void nav_push(int id){
    if(nav.index[id]>=0){nav_up(nav.index[id]);return;}
    int k=nav.heap_n++;nav.heap[k]=id;nav.index[id]=k;nav_up(k);
}
static int nav_pop(void){
    int id=nav.heap[0];nav.index[id]=-1;nav.heap_n--;
    if(nav.heap_n){nav.heap[0]=nav.heap[nav.heap_n];nav.index[nav.heap[0]]=0;
        int k=0;while(1){int l=2*k+1,r=l+1,b=k;if(l<nav.heap_n&&nav.score[nav.heap[l]]<nav.score[nav.heap[b]])b=l;if(r<nav.heap_n&&nav.score[nav.heap[r]]<nav.score[nav.heap[b]])b=r;if(b==k)break;nav_swap(b,k);k=b;}}
    return id;
}
static bool nav_plan(Vector3 from,Vector3 requested){
    nav.goal=requested;nav.active=true;nav.count=nav.next=0;nav_failed=false;
    nav.progress_pos=from;nav.progress_at=game_s;nav.retry=game_s+.8f;
    Vector3 target=requested;float total=distance(from,target);
    if(total>18)target=Vector3Lerp(from,target,18/total);
    if(demo_nav_clear(target,nav.radius)&&nav_segment(from,target)){nav.way[nav.count++]=target;return true;}
    Vector3 center=Vector3Lerp(from,target,.5f);
    nav.origin=(Vector3){center.x-(NAV_W/2)*NAV_STEP,0,center.z-(NAV_W/2)*NAV_STEP};
    memset(nav.cells,0,sizeof nav.cells);memset(nav.closed,0,sizeof nav.closed);nav.heap_n=0;nav.expansions=0;
    for(int i=0;i<NAV_N;i++){nav.index[i]=-1;nav.cost[i]=FLT_MAX;nav.parent[i]=-1;}
    int sx=(int)lroundf((from.x-nav.origin.x)/NAV_STEP),sz=(int)lroundf((from.z-nav.origin.z)/NAV_STEP);
    int start=-1;float best=FLT_MAX;
    for(int z=sz-2;z<=sz+2;z++)for(int x=sx-2;x<=sx+2;x++){
        if(x<0||x>=NAV_W||z<0||z>=NAV_W)continue;
        int i=z*NAV_W+x;if(!nav_cell(i))continue;Vector3 q=nav_point(i);
        float d=distance(from,q);if(d<best&&nav_segment(from,q)){best=d;start=i;}
    }
    if(start<0){nav_failed=true;return false;}
    nav.cost[start]=0;nav.score[start]=distance(nav_point(start),target);nav_push(start);
    int end=-1,near=start;float near_d=distance(nav_point(start),target);
    static const int dx[8]={1,-1,0,0,1,1,-1,-1},dz[8]={0,0,1,-1,1,-1,1,-1};
    while(nav.heap_n&&nav.expansions++<5000){
        int i=nav_pop();if(nav.closed[i])continue;nav.closed[i]=1;
        Vector3 q=nav_point(i);float d=distance(q,target);
        if(d<near_d){near=i;near_d=d;}
        if(d<.8f&&nav_segment(q,target)){end=i;break;}
        for(int k=0;k<8;k++){
            int x=i%NAV_W+dx[k],z=i/NAV_W+dz[k];if(x<0||x>=NAV_W||z<0||z>=NAV_W)continue;
            int j=z*NAV_W+x;if(nav.closed[j]||!nav_cell(j))continue;
            if(k>=4&&(!nav_cell(i+dx[k])||!nav_cell(i+dz[k]*NAV_W)))continue;
            Vector3 v=nav_point(j);if(fabsf(v.y-q.y)>.38f||!nav_segment(q,v))continue;
            float cost=nav.cost[i]+(k>=4?.707107f:.5f)+fabsf(v.y-q.y)*.6f;
            if(cost>=nav.cost[j])continue;
            nav.cost[j]=cost;nav.score[j]=cost+distance(v,target)*1.04f;nav.parent[j]=i;nav_push(j);
        }
    }
    // Only accept a near-goal endpoint if it is genuinely within interaction
    // distance. Never march toward an unreachable pillar or wall.
    bool exact=end>=0;
    if(end<0&&near_d<=.35f)end=near;
    if(end<0){nav_failed=true;return false;}
    static int chain[NAV_N];int n=0;for(int i=end;i>=0&&n<NAV_N;i=nav.parent[i])chain[n++]=i;
    Vector3 at=from;
    for(int k=n-1;k>=0;){
        int j=k;
        // String-pull only across body-width-clear segments; no corner cuts.
        while(j>0&&distance(at,nav_point(chain[j-1]))<6&&nav_segment(at,nav_point(chain[j-1])))j--;
        Vector3 q=nav_point(chain[j]);
        if(distance(at,q)>.12f){nav.way[nav.count++]=q;at=q;}
        k=j-1;
    }
    if(exact&&distance(at,target)>.10f&&nav_segment(at,target))nav.way[nav.count++]=target;
    if(!nav.count){nav_failed=true;return false;}
    return true;
}
static Input nav_motion(Vector3 from,Vector3 wp,float mag){
    float yaw=atan2f(wp.x-from.x,wp.z-from.z),turn=angle_delta(yaw,cam_yaw);
    return (Input){.mx=-sinf(turn)*mag,.my=cosf(turn)*mag,.lx=-Clamp(turn*.12f,-.035f,.035f),.ly=Clamp((cam_pitch+.045f)*.10f,-.022f,.022f)};
}
static bool nav_escape_segment(Vector3 from,Vector3 to){
    float d=distance(from,to);int n=(int)ceilf(d/.06f);if(n<1)n=1;
    float old=demo_nav_penetration(nav_ground(from),.35f),y=ground_y(from.x,from.z);
    for(int j=1;j<=n;j++){
        Vector3 q=nav_ground(Vector3Lerp(from,to,(float)j/n));float pen=demo_nav_penetration(q,.35f);
        if(is_water(q.x,q.z)||fabsf(q.y-y)>.35f||pen>old+.0005f)return false;
        old=pen;y=q.y;
    }return true;
}
static bool nav_find_escape(Vector3 from,Vector3 target,Vector3 *out){
    // A character inside the planner's safety margin must be able to step
    // out at its real collision width. Search all directions, not just ahead.
    float old=demo_nav_penetration(nav_ground(from),NAV_CLEAR),best=1e9f;
    for(int ring=1;ring<=3;ring++)for(int i=0;i<24;i++){
        float a=i*PI/12;Vector3 q=nav_ground(Vector3Add(from,(Vector3){sinf(a)*ring*.32f,0,cosf(a)*ring*.32f}));
        if(!nav_escape_segment(from,q))continue;
        float pen=demo_nav_penetration(q,NAV_CLEAR);
        if(old>.002f&&pen>=old-.002f)continue;
        if(old<=.002f&&!demo_nav_clear(q,.35f))continue;
        float score=pen*40+distance(q,target)*.25f+ring*.12f;
        if(score<best){best=score;*out=q;}
    }return best<1e9f;
}
static Input walk_to(Ped *p,Vector3 target){
    if(distance(p->pos,target)<.20f){nav_failed=false;return (Input){0};}
    bool changed=!nav.active||distance(nav.goal,target)>.42f;
    if(changed){nav_reset();nav.goal=target;nav.active=true;}
    if(nav.escape_until>game_s&&distance(p->pos,nav.escape)>.16f){
        if(nav_escape_segment(p->pos,nav.escape))return nav_motion(p->pos,nav.escape,.43f);
        nav.escape_until=0;
    }
    if(nav.escape_until>0){nav.escape_until=0;nav.count=nav.next=0;nav.retry=0;nav.radius=.355f;}
    // Explicitly escape an inflated-clearance deadlock before running A*.
    if(!demo_nav_clear(p->pos,nav.radius)){
        if(nav_find_escape(p->pos,target,&nav.escape)){
            nav.escape_until=game_s+2.0f;nav.count=nav.next=0;nav_failed=false;
            return nav_motion(p->pos,nav.escape,.43f);
        }
        nav.radius=.355f;
    }
    if(distance(p->pos,nav.progress_pos)>.20f){nav.progress_pos=p->pos;nav.progress_at=game_s;}
    if(nav.next<nav.count&&game_s-nav.progress_at>1.5f){
        nav.count=nav.next=0;nav.retry=0;nav.failures++;nav.radius=.355f;
    }
    if(nav.next>=nav.count){
        if(game_s<nav.retry)return (Input){0};
        nav.radius=nav.failures? .355f:NAV_CLEAR;
        if(!nav_plan(p->pos,target)){
            nav.failures++;
            if(nav.failures==1){nav.radius=.355f;nav.retry=0;nav_failed=false;return (Input){0};}
            // Give the task state machine a terminal failure, not endless replans.
            nav_failed=true;nav.retry=game_s+.15f;
            return (Input){0};
        }
    }
    while(nav.next<nav.count&&distance(p->pos,nav.way[nav.next])<.19f)nav.next++;
    if(nav.next>=nav.count){if(distance(p->pos,target)>.42f){nav_failed=true;nav.retry=game_s+.15f;}return (Input){0};}
    Vector3 wp=nav.way[nav.next];float d=distance(p->pos,wp);
    Vector3 ahead=Vector3Lerp(p->pos,wp,fminf(1,.42f/fmaxf(d,.001f)));
    if(!nav_segment(p->pos,ahead)){
        nav.count=nav.next=0;nav.retry=game_s+.15f;nav.failures++;nav.radius=.355f;
        if(nav.failures>=3)nav_failed=true;
        return (Input){0};
    }
    nav_failed=false;
    // Jog on clear straight portions, walk the last metre and around corners.
    float mag=Clamp(d*1.5f,.18f,.56f);
    if(d>1.25f&&nav.radius>=NAV_CLEAR&&nav_segment(p->pos,Vector3Lerp(p->pos,wp,fminf(1,1.35f/d))))mag=.86f;
    else if(d>1.65f)mag=.64f;
    return nav_motion(p->pos,wp,mag);
}
void demo_nav_shift(Vector3 d){maneuver_pos=Vector3Subtract(maneuver_pos,d);maneuver_start=Vector3Subtract(maneuver_start,d);escape_goal=Vector3Subtract(escape_goal,d);nav_reset();approach_ready=false;meal_spot=Vector3Subtract(meal_spot,d);retreat_goal=Vector3Subtract(retreat_goal,d);for(int i=0;i<trail_n;i++)trail[i]=Vector3Subtract(trail[i],d);}
Input demo_nav_walk(Vector3 target){return walk_to(&peds[PLAYER],target);}
static Vector3 driver_approach(int ci){
    Car *c=&cars[ci];const CarModel *m=&car_models[c->model];
    float side=m->seat.x>=0?1:-1;
    return nav_ground(Vector3Transform((Vector3){side*(m->size.x*.5f+.68f),0,m->seat.z},car_matrix(c)));
}
static Vector3 loot_approach(int ci,int variant,Vector3 from){
    Vector3 q=survive_demo_approach(ci);
    Cont *c=&conts[ci];
    // Closed furniture always stays on its front side. Loose objects and
    // pumps can be reached from another direction if a pillar blocks one side.
    if(c->kind==CT_BAG||c->kind==CT_CORPSE||c->kind==CT_PUMP||c->kind==CT_WELL){
        float angle=atan2f(from.x-c->p.x,from.z-c->p.z)+variant*PI*.25f;
        q=Vector3Add(c->p,(Vector3){sinf(angle)*1.10f,0,cosf(angle)*1.10f});
    }else{
        float side=variant==0?0:((variant%2)?1:-1)*((variant+1)/2)*.38f;
        q=Vector3Add(q,Vector3Transform((Vector3){side,0,0},MatrixRotateY(c->yaw)));
    }
    return nav_ground(q);
}

static Vector3 rear_point(int ci){
    Car *c=&cars[ci];return nav_ground(Vector3Transform((Vector3){0,0,-car_models[c->model].size.z*.5f-1.1f},car_matrix(c)));
}
static Vector3 rv_local_point(int ci,float x,float z){
    Car *c=&cars[ci];const CarModel *m=&car_models[c->model];return Vector3Transform((Vector3){x,m->trunk_center.y+.015f,z},car_matrix(c));
}
static bool rv_enter(Ped *p,int ci,Input *in){
    if(cars[ci].model!=CAR_RV||ped_rv_inside()==ci){rv_entry_until=0;return false;}
    if(ped_rv_busy())return true;
    if(rv_entry_until<=0)rv_entry_until=game_s+13;
    if(game_s>rv_entry_until){rv_entry_until=0;return false;}
    Vector3 q=rear_point(ci);status="DEMO  /  STEPPING INTO THE RV";
    if(distance(p->pos,q)>.50f){*in=walk_to(p,q);return true;}
    if(!cars[ci].trunk_open||cars[ci].trunk_angle<.85f){survive_demo_open_rv(ci,in);return true;}
    if(ped_rv_target()==ci){in->hit|=BTN_ENTER;in->held|=BTN_ENTER;return true;}
    return false;
}
static bool rv_leave(Ped *p,Input *in){
    int ci=ped_rv_inside();if(ci<0)return ped_rv_busy();
    const CarModel *m=&car_models[cars[ci].model];Vector3 q=rv_local_point(ci,0,m->trunk_center.z-m->trunk_depth*.5f+.23f);
    status="DEMO  /  STEPPING OUT OF THE RV";
    if(ped_rv_target()==ci){in->hit|=BTN_ENTER;in->held|=BTN_ENTER;return true;}
    *in=nav_motion(p->pos,q,.52f);return true;
}
static bool rv_path_clear(int ci,Vector3 a,Vector3 b){
    int n=(int)ceilf(Vector3Distance(a,b)/.08f);if(n<1)n=1;
    for(int j=1;j<=n;j++)if(!survive_rv_walk_clear(ci,Vector3Lerp(a,b,(float)j/n)))return false;
    return true;
}
static bool rv_stance(Ped *p,int ci,int variant,int cell,Input *in){
    if(ped_rv_inside()!=ci)return false;const CarModel *m=&car_models[cars[ci].model];Matrix M=car_matrix(&cars[ci]),I=MatrixInvert(M);
    Vector3 local=Vector3Transform(p->pos,I);float lo=m->trunk_center.z-m->trunk_depth*.5f+.23f,hi=m->trunk_center.z+m->trunk_depth*.5f-.32f;
    float target=hi-.42f-variant*.55f;
    if(cell>=0){Vector3 q=Vector3Transform(survive_demo_cargo_point(ci,cell),I);target=q.z+(variant%2?1:-1)*(.80f+(variant/2)*.35f);}
    target=Clamp(target,lo,hi);
    Vector3 best=local;float cost=1e9f;
    for(int k=0;k<17;k++)for(int x=0;x<3;x++){
        Vector3 q={(x-1)*.10f,m->trunk_center.y+.015f,lo+(hi-lo)*k/16};
        if(!rv_path_clear(ci,local,q))continue;
        float v=fabsf(q.z-target)+fabsf(q.x)*.15f;
        if(v<cost){best=q;cost=v;}
    }
    if(Vector3Distance(local,best)<.20f)return false;
    *in=nav_motion(p->pos,Vector3Transform(best,M),.55f);return true;
}

// Transfer is deliberately transactional at the ownership boundary. A failed
// placement leaves the item in hand, and the old vehicle remains ours.
static bool cargo_left(void){
    for(int j=0;j<CARGO_SLOTS;j++)if(cargo[j].n)return true;
    return false;
}
static bool move_access(Ped *p,int ci,int cell,Input *in){
    int inside=ped_rv_inside();
    if(inside>=0&&inside!=ci){rv_leave(p,in);return true;}
    if(cars[ci].model==CAR_RV&&inside!=ci&&rv_enter(p,ci,in))return true;
    if(ped_rv_inside()==ci){if(!placement_active()&&rv_stance(p,ci,move_variant%3,cell,in))return true;}
    else{Vector3 q=rear_point(ci);if(distance(p->pos,q)>.50f){*in=walk_to(p,q);return true;}}
    return false;
}
static bool move_belongings(Ped *p,Input *in){
    if(move_to<0)return false;
    int old=sv.home_car;
    if(old<0||!cars[old].used||move_to>=MAX_CARS||!cars[move_to].used){
        status="DEMO  /  KEEPING BELONGINGS - VEHICLE UNAVAILABLE";return true;
    }
    if(game_s<move_retry){status="DEMO  /  CHECKING CARGO TRANSFER";return true;}
    if(game_s>move_deadline){placement_cancel();nav_reset();move_variant++;move_retry=game_s+2;move_deadline=game_s+45;rv_entry_until=0;return true;}
    if(move_slot>=0){
        if(!pack[move_slot].n){move_slot=-1;move_cell=-1;move_variant=0;move_deadline=game_s+45;move_retry=game_s+1.5f;nav_reset();return true;}
        status="DEMO  /  CARRYING BELONGINGS TO REPLACEMENT VEHICLE";
        if(move_access(p,move_to,-1,in))return true;
        if(survive_demo_store(move_to,move_slot,in))return true;
        placement_cancel();move_variant++;move_retry=game_s+2;nav_reset();return true;
    }
    if(move_cell>=0&&!survive_demo_cargo_present(old,move_cell)){
        if(hand_slot>=0&&hand_slot<PACK_SLOTS&&pack[hand_slot].n)move_slot=hand_slot;
        move_cell=-1;move_deadline=game_s+45;move_retry=game_s+1.5f;nav_reset();return true;
    }
    if(cargo_left()){
        if(move_cell<0)move_cell=survive_demo_cargo_candidate(old,-1,false);
        if(move_cell<0){
            // Make room in the hotbar by physically loading one held stack.
            for(int j=0;j<PACK_SLOTS;j++)if(pack[j].n){move_slot=j;break;}
            status="DEMO  /  MAKING ROOM FOR REMAINING BELONGINGS";
            move_retry=game_s+1;return true;
        }
        status="DEMO  /  RETRIEVING BELONGINGS FROM OLD VEHICLE";
        if(move_access(p,old,move_cell,in))return true;
        if(survive_demo_retrieve(old,move_cell,in))return true;
        move_variant++;move_retry=game_s+1;nav_reset();return true;
    }
    if(ped_rv_inside()>=0){rv_leave(p,in);return true;}
    // Shut the old hatch before leaving it behind.
    if(cars[old].model!=CAR_PICKUP&&cars[old].trunk_open){Vector3 q=rear_point(old);if(distance(p->pos,q)>.5f)*in=walk_to(p,q);else survive_demo_close_rv(old,in);return true;}
    status="DEMO  /  ALL BELONGINGS MOVED - SWITCHING VEHICLES";
    Vector3 q=driver_approach(move_to);
    if(distance(p->pos,q)>.55f){*in=walk_to(p,q);return true;}
    if(car_claim(move_to)){move_to=-1;recovery_effect=recovery_car=-1;returning=true;sort_due=true;care_due=true;failed_load_mask=0;nav_reset();}
    return true;
}
static bool personal_break(Ped *p,int home,Input *in){
    if(break_until>game_s){
        status=smoking_break?"DEMO  /  TAKING A SMOKE BREAK":"DEMO  /  TAKING IN THE SCENERY";
        in->lx=sinf(game_s*.32f)*.0017f;
        return true;
    }
    if(game_s<next_break||home<0||!cars[home].used||distance(p->pos,cars[home].pos)>12||on_road(p->pos.x,p->pos.z)||sv.food<35||sv.water<35||sv.bleed>.01f)return false;
    int it=item_find("cigs"),lighter=item_find("lighter"),matches=item_find("matches");
    smoking_break=it>=0&&pack_count(it)>0&&(pack_count(lighter)>0||pack_count(matches)>0);
    if(smoking_break){
        for(int j=0;j<PACK_SLOTS;j++)if(pack[j].n&&pack[j].item==it){hand_select(j);break;}
        pack_take(pack,PACK_SLOTS,it,1);if(!pack_count(lighter))pack_take(pack,PACK_SLOTS,matches,1);
        survive_use_visual(it);ped_play(PLAYER,A_INTERACT);
    }
    break_until=game_s+frand(8,15);next_break=break_until+frand(95,180);
    return true;
}
static bool check_shotgun(Ped *p,Input *in){
    if(!weapon_check&&game_s>=next_weapon_check&&weapon_owned(W_SHOTGUN)&&pack_count(item_find("shells"))>0){
        weapon_check=true;next_weapon_check=game_s+60;
    }
    if(!weapon_check)return false;
    if(!weapon_owned(W_SHOTGUN)){weapon_check=false;return false;}
    status="DEMO  /  CHECKING AND RELOADING SHOTGUN";
    if(p->weapon!=W_SHOTGUN){if(game_s>=action_pause){in->hit=BTN_NEXT;action_pause=game_s+.8f;}return true;}
    if(p->reload_s>0)return true;
    if(p->clip_ammo<2&&pack_count(item_find("shells"))>0){in->hit=BTN_RELOAD;return true;}
    weapon_stow();weapon_check=false;action_pause=game_s+1.2f;return true;
}

// A separate, interruptible survival job. Never restart furniture sorting
// while thirsty; remember failed approaches until the need is resolved.
static int need_now(void){
    if(sv.bleed>.04f)return E_BANDAGE;
    if(sv.water<60||(survival_need==E_DRINK&&sv.water<78))return E_DRINK;
    if(peds[PLAYER].health<45||(survival_need==E_HEAL&&peds[PLAYER].health<65))return E_HEAL;
    if(sv.food<48||(survival_need==E_EAT&&sv.food<68))return E_EAT;
    return -1;
}
static bool need_matches(int need,int effect){return need==effect||((need==E_BANDAGE||need==E_HEAL)&&(effect==E_BANDAGE||effect==E_HEAL));}
static bool survival_rejected(uint32_t key){for(int j=0;j<32;j++)if(survival_bad[j]==key&&key)return true;return false;}
static bool survival_job(Ped *p,Input *in){
    int need=need_now();
    if(need<0){if(survival_need>=0){survival_need=survival_cell=-1;walking_to=-1;walking_key=0;returning=false;nav_reset();}return false;}
    if(need!=survival_need){
        survival_need=need;survival_cell=-1;survival_variant=0;survival_retry=0;survival_search_at=0;memset(survival_bad,0,sizeof survival_bad);survival_bad_next=0;
        placement_cancel();starter_sort=sort_due=sort_resume=false;sort_cell=-1;care_stage=meal_stage=0;break_until=0;weapon_check=false;weapon_stow();load_slot=-1;load_mask=0;returning=false;walking_to=-1;walking_key=0;nav_reset();
    }
    status=need==E_DRINK?"DEMO / PRIORITY: FINDING WATER":need==E_EAT?"DEMO / PRIORITY: FINDING FOOD":"DEMO / PRIORITY: TREATING INJURIES";
    if(game_s<wait_until)return true;
    if(use_slot(need)||((need==E_HEAL||need==E_BANDAGE)&&use_slot(need==E_HEAL?E_BANDAGE:E_HEAL))){wait_until=game_s+.65f;survival_cell=-1;return true;}
    int home=sv.home_car;
    if(home>=0&&cars[home].used){
        if(survival_cell<0&&game_s>=survival_retry){
            for(int j=0;j<CARGO_SLOTS;j++)if(cargo[j].n&&need_matches(need,items[cargo[j].item].effect)&&survive_demo_cargo_candidate(home,cargo[j].item,false)>=0){survival_cell=survive_demo_cargo_candidate(home,cargo[j].item,false);survival_variant=0;survival_search_at=game_s+12;nav_reset();break;}
        }
        if(survival_cell>=0){
            if(!survive_demo_cargo_present(home,survival_cell)){survival_cell=-1;return true;}
            if(game_s>=survival_search_at){survival_variant++;survival_search_at=game_s+8;nav_reset();}
            if(survival_variant>=3){survival_cell=-1;survival_retry=game_s+45;}
            else {move_variant=survival_variant;if(move_access(p,home,survival_cell,in))return true;if(survive_demo_retrieve(home,survival_cell,in))return true;survival_variant++;nav_reset();return true;}
        }
    }
    // A full hand can be cleared by physically stowing a nonessential stack.
    // This is a single bounded attempt, not a retrieve/re-sort cycle.
    if(free_hands()==0&&home>=0&&cars[home].used&&game_s>=survival_retry){
        if(load_slot<0){load_slot=organize_next(stow_mask());survival_search_at=game_s+15;survival_variant=0;nav_reset();}
        if(load_slot>=0){
            if(!pack[load_slot].n){load_slot=-1;placement_cancel();nav_reset();return true;}
            if(game_s<survival_search_at){move_variant=survival_variant;if(move_access(p,home,-1,in))return true;if(survive_demo_store(home,load_slot,in))return true;survival_variant++;}
            placement_cancel();load_slot=-1;survival_retry=game_s+30;
        }
    }
    if(ped_rv_inside()>=0){rv_leave(p,in);return true;}
    int ci=walking_to;
    if(ci<0||ci>=MAX_CONTS||!conts[ci].used||conts[ci].key!=walking_key||survival_rejected(walking_key)){
        ci=-1;float best=1e9f;
        for(int j=0;j<MAX_CONTS;j++){
            Cont *c=&conts[j];if(!c->used||survival_rejected(c->key))continue;
            float d=distance(p->pos,c->p);if(d>120)continue;
            bool well=need==E_DRINK&&c->kind==CT_WELL&&survive_source_available(j);
            if(!well&&survive_demo_loot_score(j,need,true)<0)continue;
            if(d<best){best=d;ci=j;}
        }
        walking_to=ci;walking_key=ci>=0?conts[ci].key:0;survival_variant=0;survival_search_at=game_s+22;approach_ready=false;nav_reset();
    }
    if(ci>=0){
        if(!approach_ready){approach_goal=loot_approach(ci,survival_variant,p->pos);approach_ready=true;}
        Vector3 door,q=approach_goal;bool inside=false;bool room=world_loot_room(ci,p->pos,&door,&inside);
        if(room&&!inside)q=door;
        if(distance(p->pos,q)>.48f&&game_s<survival_search_at&&!(nav_failed&&game_s>=nav.retry)){*in=walk_to(p,q);return true;}
        if(distance(p->pos,q)<=.48f&&(!room||inside)&&game_s<survival_search_at){
            if(conts[ci].kind==CT_WELL?survive_demo_fluid(ci,in):survive_demo_collect(ci,need,in)>0)return true;
        }
        survival_variant++;approach_ready=false;survival_search_at=game_s+12;nav_reset();
        if(survival_variant>=5){survival_bad[survival_bad_next++%32]=walking_key;walking_to=-1;walking_key=0;}
        return true;
    }
    // No viable local source. Return to the vehicle and look at the next stop,
    // rather than repeatedly moving the same object in the RV.
    survival_cell=-1;load_slot=-1;placement_cancel();returning=true;starter_sort=sort_due=care_due=false;meal_stage=care_stage=0;
    return false;
}
static int choose_meal(void){
    for(int i=0;i<nrecipes;i++){Recipe *r=&recipes[i];if(!r->fire)continue;bool ok=true;
        for(int j=0;j<r->nin;j++)if(pack_count(r->in[j])<r->in_n[j])ok=false;
        if(ok)return i;
    }return -1;
}
static bool safe_camp_spot(Vector3 from,Vector3 *out){
    for(int ring=2;ring<=7;ring++)for(int k=0;k<12;k++){
        float a=k*PI/6;Vector3 q=nav_ground(Vector3Add(from,(Vector3){sinf(a)*ring,0,cosf(a)*ring}));
        if(on_road(q.x,q.z)||!demo_nav_clear(q,1.7f))continue;
        *out=q;return true;
    }return false;
}
static int care_choice(int home){
    Car *c=&cars[home];int best=-1;float score=0;
    for(int i=0;i<nitems;i++){
        Item *t=&items[i];float v=0;int e=t->effect;
        if(e==E_DRINK&&sv.water<72)v=85-sv.water;
        if(e==E_EAT&&sv.food<68&&t->sick<.15f)v=85-sv.food;
        if(e==E_HEAL&&peds[PLAYER].health<80)v=100-peds[PLAYER].health;
        if(e==E_CURE&&sv.sick>15)v=sv.sick;
        if(e==E_FUEL&&c->fuel<c->fuel_max*.55f&&c->fuel_max-c->fuel>=t->value)v=24;
        if(e==E_ENGINE&&c->engine<80&&!(c->missing_parts&32)&&(t->value<30||pack_count(item_find("toolkit"))))v=100-c->engine;
        if(e==E_RADIATOR&&c->radiator<75&&!(c->missing_parts&64))v=100-c->radiator;
        if(e==E_BATTERY&&c->battery<65&&!(c->missing_parts&16))v=100-c->battery;
        if(e==E_TIRE&&!(c->missing_parts&15)&&(t->value<90||pack_count(item_find("jack")))){float w=100;for(int j=0;j<4;j++)w=fminf(w,c->tire[j]);if(w<65)v=100-w;}
        if(v>score&&(pack_count(i)>0||survive_demo_cargo_candidate(home,i,false)>=0)){score=v;best=i;}
    }return best;
}
static bool care_activity(Ped *p,int home,Input *in){
    if(!care_stage){
        if(!care_due)return false;care_due=false;care_until=game_s+28;care_item=care_choice(home);
        if(care_item>=0){care_cell=pack_count(care_item)>0?-1:survive_demo_cargo_candidate(home,care_item,false);care_stage=care_cell>=0?1:2;nav_reset();}
        else if(!built_camp&&pack_count(item_find("wood"))>=6){
            int recipe=-1;for(int j=0;j<nrecipes;j++)if(!strcmp(recipes[j].id,"floor_panel")&&recipe_can(j)){recipe=j;break;}
            Vector3 q;
            if(recipe>=0&&safe_camp_spot(cars[home].pos,&q)&&recipe_make(recipe)){
                build_spot=q;build_stance=nav_ground(Vector3Add(q,(Vector3){0,0,1.6f}));
                if(!demo_nav_clear(build_stance,.46f)){care_stage=0;return false;}
                care_stage=3;built_camp=true;build_baseline=survive_demo_build_count();care_until=game_s+25;ped_play(PLAYER,A_INTERACT);nav_reset();
            }
        }
        if(!care_stage)return false;
    }
    if(game_s>care_until){placement_cancel();care_stage=0;return false;}
    if(care_stage==1){
        Vector3 q=rear_point(home);status="DEMO  /  RETRIEVING NEEDED SUPPLIES";
        if(distance(p->pos,q)>.55f){*in=walk_to(p,q);return true;}
        if(survive_demo_cargo_present(home,care_cell)){if(survive_demo_retrieve(home,care_cell,in))return true;care_stage=0;return false;}
        care_stage=2;nav_reset();
    }
    if(care_stage==2){
        if(distance(p->pos,cars[home].pos)>4.8f){*in=walk_to(p,driver_approach(home));return true;}
        for(int j=0;j<PACK_SLOTS;j++)if(pack[j].n&&pack[j].item==care_item){hand_select(j);if(item_use(care_item)){survive_use_visual(care_item);ped_play(PLAYER,A_INTERACT);status="DEMO  /  USING SUPPLIES AND SERVICING RV";wait_until=game_s+2.4f;}break;}
        care_stage=0;return true;
    }
    if(survive_demo_build_count()>build_baseline){care_stage=0;wait_until=game_s+1.5f;status="DEMO  /  CAMP PLATFORM BUILT";return true;}
    status="DEMO  /  BUILDING A SMALL CAMP PLATFORM";
    if(distance(p->pos,build_stance)>.35f){*in=walk_to(p,build_stance);return true;}
    for(int j=0;j<PACK_SLOTS;j++)if(pack[j].n&&pack[j].item==item_find("floor_panel")){if(survive_demo_build(j,build_spot,in))return true;break;}
    placement_cancel();care_stage=0;return false;
}
static bool meal_activity(Ped *p,int home,Input *in){
    if(!meal_stage){
        if(game_s<next_meal)return false;
        int r=choose_meal();int wood=item_find("wood"),lighter=item_find("lighter"),matches=item_find("matches");
        bool fire=sv.camp_fire>0&&distance(p->pos,sv.camp_p)<5;
        if(r<0||(!fire&&pack_count(wood)<2)){next_meal=game_s+12;return false;}
        meal_recipe=r;meal_until=game_s+35;meal_retrieve=-1;
        if(!fire&&!pack_count(lighter)&&!pack_count(matches)){
            int cell=survive_demo_cargo_candidate(home,lighter,false);
            if(cell<0){next_meal=game_s+20;return false;}
            meal_retrieve=cell;meal_stage=1;
        }else meal_stage=2;
        nav_reset();
    }
    if(game_s>=meal_until){meal_stage=0;next_meal=game_s+45;return false;}
    if(meal_stage==1){
        Vector3 q=rear_point(home);status="DEMO  /  FETCHING COOKING SUPPLIES";
        if(distance(p->pos,q)>.55f){*in=walk_to(p,q);return true;}
        if(survive_demo_cargo_present(home,meal_retrieve)){if(survive_demo_retrieve(home,meal_retrieve,in))return true;meal_stage=0;next_meal=game_s+45;return false;}
        meal_stage=2;nav_reset();
    }
    if(meal_stage==2){
        if(sv.camp_fire>0&&distance(p->pos,sv.camp_p)<5){meal_stage=4;meal_ready=game_s+5;}
        else{
            if(!safe_camp_spot(p->pos,&meal_spot)){meal_stage=0;next_meal=game_s+30;return false;}
            meal_stage=3;nav_reset();
        }
    }
    if(meal_stage==3){
        status="DEMO  /  SETTING UP A COOKING SPOT";
        if(distance(p->pos,meal_spot)>.55f){*in=walk_to(p,meal_spot);return true;}
        if(!item_use(item_find("wood"))){meal_stage=0;next_meal=game_s+30;return false;}
        meal_stage=4;meal_ready=game_s+6;ped_play(PLAYER,A_INTERACT);return true;
    }
    if(meal_stage==4){
        status="DEMO  /  COOKING AT THE CAMPFIRE";
        Vector3 q=Vector3Subtract(sv.camp_p,cam.position);float ey=angle_delta(atan2f(q.x,q.z),cam_yaw);in->lx=-Clamp(ey,-.025f,.025f);in->ly=Clamp((cam_pitch+.28f)*.08f,-.022f,.022f);
        if(game_s<meal_ready)return true;
        if(recipe_make(meal_recipe)){meal_item=recipes[meal_recipe].out;survive_use_visual(meal_item);ped_play(PLAYER,A_INTERACT);meal_stage=5;meal_ready=game_s+2;return true;}
        meal_stage=0;next_meal=game_s+35;return false;
    }
    status="DEMO  /  ENJOYING A COOKED MEAL";
    if(game_s<meal_ready)return true;
    if(meal_item>=0&&items[meal_item].kind==IK_FOOD&&sv.food<88)item_use(meal_item);
    else if(meal_item>=0&&items[meal_item].kind==IK_DRINK&&sv.water<85)item_use(meal_item);
    meal_stage=0;next_meal=game_s+90;return true;
}
static Input demo_control_inner(void)
{
    Input in = { 0 };
    Ped *p = &peds[PLAYER];
    Car *car = p->car >= 0 && p->state == PS_IN_CAR ? &cars[p->car] : NULL;
    if (car){
        if(!in_vehicle_last){in_vehicle_last=true;visit_active=false;survival_need=survival_cell=-1;survival_retry=game_s+20;departing=true;depart_x=car->pos.x+world_ox;depart_z=car->pos.z+world_oz;depart_road_s=road_s(car->pos);depart_until=game_s+6;road_until=game_s+6;hatch_close_until=0;drive_last_progress=game_s;merge_active=false;escape_route=false;remember_area(car->pos);returning=false;walking_to=-1;walking_key=0;}
        nav_reset();return_variant=0;return_attempt_until=0;retreat_until=0;return drive(p, car);
    }
    if(in_vehicle_last&&p->state!=PS_EXITING){in_vehicle_last=false;if(stop_until<game_s)stop_until=game_s+65;}
    if (p->state == PS_ENTERING || p->state == PS_EXITING || p->state == PS_RAGDOLL) return in;
    if (search_ci >= 0||ped_rv_busy()) return in;
    if(survive_fluid_active())return in;
    if((p->health<75||sv.bleed>.01f)&&(use_slot(E_BANDAGE)||use_slot(E_HEAL))){status="DEMO / TREATING INJURIES";wait_until=game_s+.65f;return in;}
    if(need_now()>=0||survival_need>=0){if(survival_job(p,&in))return in;}
    if(need_now()<0&&sv.rest<35&&sv.water>45&&sv.food>35&&survive_rv_checkpoint()){
        int home=sv.home_car;
        if(ped_rv_inside()==home){survive_sleep(3);status="DEMO / RESTING IN RV";return in;}
        if(distance(p->pos,cars[home].pos)<25&&rv_enter(p,home,&in))return in;
    }
    if(sleeping()||game_s<action_pause)return in;
    if(move_to>=0){move_belongings(p,&in);return in;}
    if(ped_rv_inside()>=0&&load_slot<0&&!starter_sort){rv_leave(p,&in);return in;}
    if(survive_fluid_active()){status="DEMO  /  TRANSFERRING LIQUID - WAITING";return in;}
    if(survive_demo_pickups()>pick_baseline){
        pick_baseline=survive_demo_pickups();pickup_hold=game_s+frand(.20f,.45f);failed_load_mask&=~(1u<<hand_slot);
        if(walking_to>=0&&walking_to<MAX_CONTS&&conts[walking_to].used&&!survive_demo_has_item(walking_to,recovery_effect)){remember(conts[walking_to].key,900);walking_to=-1;walking_key=0;stops_left--;}
        if(recovery_effect<0){if(!essential_slot(hand_slot))load_mask|=1u<<hand_slot;batch_count++;if(initial_loading||free_hands()==0){if(initial_loading&&starter_sort)load_mask|=stow_mask();if(!initial_loading){resume_loot=stops_left>0&&game_s<stop_until;resume_key=walking_key;}load_slot=organize_next(load_mask);if(load_slot>=0){carry_until=game_s+.30f;load_baseline=survive_demo_placement_commits();load_deadline=game_s+40;load_variant=0;nav_reset();}}}
        startup_loot=-1;
    }
    if(game_s<pickup_hold){status="DEMO  /  HOLDING PICKED-UP ITEM";return in;}
    if(starter_sort&&sort_initial&&sv.home_car>=0&&cars[sv.home_car].used&&rv_enter(p,sv.home_car,&in))return in;
    if(game_s<sort_pause_until)return in;
    if(!starter_sort&&startup_loot>=0&&game_s<load_deadline&&conts[startup_loot].used){
        if(game_s>=start_attempt_until||(nav_failed&&game_s>=nav.retry)){start_variant++;start_attempt_until=game_s+5;approach_ready=false;nav_reset();}
        if(start_variant<5){
            Vector3 q=conts[startup_loot].p;float d=distance(p->pos,q);status="DEMO  /  WALKING TO A LOOSE ITEM";
            if(start_variant){if(!approach_ready){approach_goal=loot_approach(startup_loot,start_variant,p->pos);approach_ready=true;}if(distance(p->pos,approach_goal)>.42f)return walk_to(p,approach_goal);}
            else if(d>1.35f)return walk_to(p,q);
            status="DEMO  /  LOOKING AT ITEM - PICK UP";survive_demo_collect(startup_loot,-1,&in);return in;
        }
    }
    if(!starter_sort&&startup_loot>=0){if(ntried<24)tried[ntried++]=conts[startup_loot].key;startup_loot=-1;initial_loading=false;approach_ready=false;nav_reset();returning=true;}
    if(load_slot>=0){
        if(survive_demo_placement_commits()>load_baseline||!pack[load_slot].n){
            load_try_until=0;
            if(!pack[load_slot].n)load_mask&=~(1u<<load_slot);
            load_slot=organize_next(load_mask);
            if(load_slot>=0){load_baseline=survive_demo_placement_commits();carry_until=game_s+.30f;load_deadline=game_s+35;load_variant=0;return in;}
            initial_loading=false;batch_count=0;returning=!resume_loot;
            // Keep scavenging after unloading; sort only once before departure.
            resume_loot=false;wait_until=game_s+.65f;return in;
        }
        if(game_s<carry_until){status="DEMO  /  HOLDING PICKED-UP ITEM";return in;}
        int home=sv.home_car;
        if(home>=0&&cars[home].used&&game_s<load_deadline&&recovery_effect<0){
            Car *c=&cars[home];
            if(c->model==CAR_RV&&ped_rv_inside()!=home&&rv_enter(p,home,&in))return in;
            if(load_try_until<=0)load_try_until=game_s+7;
            if((nav_failed&&game_s>=nav.retry)||game_s>load_try_until){load_variant++;load_try_until=game_s+7;nav_reset();placement_cancel();}
            if(load_variant>=4){load_deadline=game_s;return in;}
            float x=load_variant?((load_variant%2)?1:-1)*((load_variant+1)/2)*.40f:0;
            Vector3 rear=Vector3Transform((Vector3){x,0,-car_models[c->model].size.z*.5f-1.1f},car_matrix(c));
            if(!placement_active()){if(ped_rv_inside()==home){if(rv_stance(p,home,load_variant,-1,&in)){status="DEMO  /  REPOSITIONING INSIDE RV";return in;}}
            else if(distance(p->pos,rear)>.55f){status="DEMO  /  CARRYING ITEM TO TRUNK";return walk_to(p,rear);}}
            if(survive_demo_store(home,load_slot,&in)){status=placement_active()?"DEMO  /  ALIGNING AND GROUPING ITEMS":"DEMO  /  OPENING HATCH";return in;}
            load_variant++;load_try_until=game_s+7;nav_reset();placement_cancel();return in;
        }
        // A bulky or obstructed object stays in the hotbar. Do not lose it or abandon the whole sorting job.
        placement_cancel();failed_load_mask|=1u<<load_slot;load_mask&=~(1u<<load_slot);load_slot=organize_next(load_mask);load_try_until=0;load_variant=0;nav_reset();
        if(load_slot>=0){load_baseline=survive_demo_placement_commits();load_deadline=game_s+45;carry_until=game_s+.65f;return in;}
        load_mask=0;batch_count=0;initial_loading=false;returning=!resume_loot;resume_loot=false;wait_until=game_s+.7f;return in;
    }
    // First organize the starter cargo by physically withdrawing each unsorted
    // object and replacing it through the normal wireframe placement controls.
    if(starter_sort){
        int home=sv.home_car;
        if(home<0||game_s>=sort_until||sort_budget<=0){starter_sort=false;sort_cell=-1;returning=!sort_resume;sort_resume=false;}
        else if(sort_cell>=0&&sort_try_until>0&&game_s>sort_try_until){sort_variant++;sort_try_until=game_s+8;nav_reset();if(sort_variant>=3){sort_skipped|=UINT64_C(1)<<sort_cell;sort_cell=-1;sort_budget--;sort_variant=0;}return in;}
        else if(sort_initial){sort_initial=false;initial_inspected=ped_rv_inside()==home;sort_cell=survive_demo_sort_candidate(home,sort_skipped);sort_variant=0;sort_try_until=game_s+9;sort_pause_until=game_s+.45f;return in;}
        else{
            if(sort_cell>=0&&!survive_demo_cargo_present(home,sort_cell)){
                failed_load_mask&=~(1u<<hand_slot);load_mask|=1u<<hand_slot;load_slot=hand_slot;load_baseline=survive_demo_placement_commits();load_deadline=game_s+25;carry_until=game_s+.7f;sort_skipped|=UINT64_C(1)<<sort_cell;sort_cell=-1;sort_budget--;sort_variant=0;sort_try_until=0;return in;
            }
            if(sort_cell<0){sort_cell=survive_demo_sort_candidate(home,sort_skipped);sort_variant=0;sort_try_until=game_s+8;}
            if(sort_cell>=0){
                Vector3 q=rear_point(home);if(sort_variant){Car *c=&cars[home];q=nav_ground(Vector3Transform((Vector3){sort_variant==1?.62f:-.62f,0,-car_models[c->model].size.z*.5f-.75f},car_matrix(c)));}
                status="DEMO  /  MOVING FURNITURE AND SORTING SUPPLIES";
                if(ped_rv_inside()!=home&&rv_enter(p,home,&in))return in;
                if(ped_rv_inside()==home){if(rv_stance(p,home,sort_variant,sort_cell,&in))return in;}
                else if(distance(p->pos,q)>.42f)return walk_to(p,q);
                if(survive_demo_retrieve(home,sort_cell,&in))return in;
                sort_try_until=game_s-.01f;return in;
            }
            if(sort_cell<0){unsigned m=stow_mask()&~failed_load_mask;load_mask|=m;load_slot=organize_next(load_mask);if(load_slot>=0){load_baseline=survive_demo_placement_commits();load_deadline=game_s+30;carry_until=game_s+.45f;load_variant=0;return in;}}
            starter_sort=false;returning=!sort_resume;sort_resume=false;sort_cell=-1;
        }
        if(!starter_sort&&startup_loot>=0){initial_loading=true;returning=false;load_deadline=game_s+35;start_attempt_until=game_s+8;start_variant=0;nav_reset();}
        if(!starter_sort&&ped_rv_inside()>=0){rv_leave(p,&in);return in;}
        if(!starter_sort&&startup_loot>=0)return in;
    }
    if (recovery_effect>=0&&recovery_car>=0&&cars[recovery_car].used){
        Car *c=&cars[recovery_car];
        int effect=needed_part(c);
        if(c->missing_parts&&effect>=0){int part=effect==E_TIRE?0:effect==E_BATTERY?4:effect==E_ENGINE?5:6;while(part<3&&!(c->missing_parts&(1u<<part)))part++;int it=car_part_item(part);bool have=false;for(int j=0;j<PACK_SLOTS;j++)if(pack[j].n&&pack[j].item==it)have=true;if(have){Vector3 q=survive_demo_part_approach(recovery_car,effect);status="DEMO  /  FITTING VEHICLE COMPONENT";if(distance(p->pos,q)>.42f)return walk_to(p,q);if(survive_demo_fit_part(recovery_car,effect,&in))return in;}}
        if(distance(p->pos,c->pos)<5 && needed_part(c)>=0 && use_slot(needed_part(c))){wait_until=game_s+1;status="DEMO  /  REPAIRING DISABLED VEHICLE";return in;}
        if(needed_part(c)<0){recovery_effect=-1;returning=true;}
    }
    if(recovery_effect<0&&!starter_sort&&sv.home_car>=0&&cars[sv.home_car].used&&(care_stage||(returning&&!sort_due&&!meal_stage))&&care_activity(p,sv.home_car,&in))return in;
    if(recovery_effect<0&&need_now()<0&&sv.home_car>=0&&cars[sv.home_car].used&&(meal_stage||returning||free_hands()==0)&&meal_activity(p,sv.home_car,&in))return in;
    if (need_now()<0&&!placement_active() && supplies(p, NULL)) return in;
    if(recovery_effect<0&&need_now()<0&&!placement_active()&&(returning||weapon_check||break_until>game_s)){
        if(check_shotgun(p,&in))return in;
        if(personal_break(p,sv.home_car,&in))return in;
    }
    if(!returning&&free_hands()==0&&recovery_effect<0){unsigned m=stow_mask()&~failed_load_mask;if(!m){for(int j=0;j<PACK_SLOTS;j++)if(pack[j].n&&strcmp(items[pack[j].item].id,"wood")&&strcmp(items[pack[j].item].id,"lighter")){m=1u<<j;break;}}m&=~failed_load_mask;if(m){load_mask|=m;load_slot=organize_next(load_mask);load_baseline=survive_demo_placement_commits();load_deadline=game_s+35;carry_until=game_s+.4f;resume_loot=true;load_variant=0;nav_reset();return in;}}

    if(!returning&&stop_until>0&&game_s>=stop_until){
        // Finish reachable local loot, not just an arbitrary number of containers.
        if(recovery_effect<0&&free_hands()>0&&nearby_supplies(p->pos,75,false)>=0)stop_until=game_s+90;
        else{returning=true;walking_to=-1;walking_key=0;}
    }
    if (!returning) {
        int ci = walking_to>=0&&walking_to<MAX_CONTS&&conts[walking_to].used&&conts[walking_to].key==walking_key&&((conts[walking_to].kind==CT_PUMP||conts[walking_to].kind==CT_WELL)?survive_source_available(walking_to):survive_demo_loot_score(walking_to,recovery_effect,true)>=0)?walking_to:nearby_supplies(p->pos,75,false);
        if (ci >= 0 && stops_left > 0) {
            if (walking_to != ci||walking_key!=conts[ci].key) {
                walking_to = ci;walking_key=conts[ci].key;
                walk_best = 1e9f;
                walk_deadline = game_s + 30;collect_target=-1;approach_variant=0;approach_ready=false;nav_reset();
                at_shop_door = false;
            }
            Cont *c = &conts[ci];
            if(!approach_ready){approach_goal=loot_approach(ci,approach_variant,p->pos);approach_ready=true;}
            Vector3 target = approach_goal, door;bool inside=false;
            bool room=world_loot_room(ci,p->pos,&door,&inside);
            if(room&&!inside){target=door;status="DEMO  /  WALKING THROUGH BUILDING ENTRANCE";}
            else if (world_kind == WORLD_CITY && !at_shop_door && city_shop_door(ci, &door)) {
                if (distance(p->pos, door) < .6f) { at_shop_door = true; walk_best = 1e9f;nav_reset(); }
                else target = door;
            }
            if (trail_n < 128 &&
                (trail_n == 0 || distance(trail[trail_n - 1], p->pos) > 1.8f)) trail[trail_n++] = p->pos;
            float d = distance(p->pos, target);
            if (d < walk_best - .6f) { walk_best = d; walk_deadline = game_s + 18; }
            status = room&&!inside?"DEMO  /  WALKING THROUGH BUILDING ENTRANCE":"DEMO  /  SEARCHING FOR SUPPLIES";
            if (distance(p->pos,target) < .45f || walk_deadline < game_s || (nav_failed&&game_s>=nav.retry)) {
                if(distance(p->pos,target)<.45f&&(!room||inside)){
                    if(!at_shop_door&&world_kind==WORLD_CITY&&city_shop_door(ci,&door)){at_shop_door=true;nav_reset();return in;}
                    if(collect_target!=ci){collect_target=ci;collect_deadline=game_s+5;}
                    if(game_s<collect_deadline&&(c->kind==CT_PUMP||c->kind==CT_WELL)){if(survive_demo_fluid(ci,&in)){status="DEMO  /  AIMING AT LIQUID SOURCE";return in;}}
                    else if(game_s<collect_deadline){int action=survive_demo_collect(ci,recovery_effect,&in);if(action){status=action==2?"DEMO  /  PICKING UP AN ITEM":"DEMO  /  OPENING OR AIMING AT AN ITEM";if(action==2){collect_deadline=game_s+7;if(recovery_effect>=0){returning=true;walking_to=-1;}}return in;}}
                }
                if(!room||inside){if(approach_variant<4){approach_variant++;approach_ready=false;collect_target=-1;walk_deadline=game_s+8;nav_reset();return in;}}
                else if(approach_variant<2){approach_variant++;approach_ready=false;walk_deadline=game_s+8;nav_reset();return in;}
                if (ntried == 24) ntried = 0;
                tried[ntried++] = c->key;remember(c->key,survive_demo_has_item(ci,recovery_effect)?75:900);
                stops_left--;
                walking_to = -1;walking_key=0;
                return in;
            }
            return walk_to(p, target);
        }
        // Finish the local cluster, then drive the RV to the next cluster
        // rather than shuttling cargo back and forth across the landscape.
        if(visit_active&&world_kind!=WORLD_CITY&&recovery_effect<0&&need_now()<0&&sv.home_car>=0&&cars[sv.home_car].used&&needed_part(&cars[sv.home_car])<0){
            int remote=nearby_supplies(cars[sv.home_car].pos,75,true);
            if(remote>=0&&distance(cars[sv.home_car].pos,conts[remote].p)>foot_loot_radius){parking_key=conts[remote].key;parking_deadline=0;}
        }
        returning = true;
    }
    if(returning&&need_now()<0&&load_mask&&recovery_effect<0){load_slot=organize_next(load_mask);if(load_slot>=0){load_baseline=survive_demo_placement_commits();load_deadline=game_s+40;carry_until=game_s+.6f;load_variant=0;return in;}load_mask=0;batch_count=0;}
    int home = sv.home_car;
    if(returning&&sort_due&&need_now()<0&&sv.water>75&&sv.food>65&&recovery_effect<0&&home>=0&&cars[home].used&&cars[home].model==CAR_RV){sort_due=false;starter_sort=true;sort_initial=false;sort_cell=-1;sort_budget=10;sort_until=game_s+65;sort_try_until=0;sort_variant=0;sort_skipped=0;sort_resume=false;nav_reset();return in;}
    if(home>=0&&cars[home].used&&needed_part(&cars[home])>=0){
        bool have=false;int effect=needed_part(&cars[home]);for(int j=0;j<PACK_SLOTS;j++)if(pack[j].n&&items[pack[j].item].effect==effect)have=true;
        if(!have){
            int replacement=-1;float best=1e9f;for(int i=0;i<MAX_CARS;i++){Car *c=&cars[i];if(!c->used||i==home||c->driver>=0||c->ai==AI_WRECK||c->ai==AI_COP||needed_part(c)>=0)continue;float d=distance(p->pos,c->pos);if(d>=45)continue;const CarModel *a=&car_models[cars[home].model],*b=&car_models[c->model];if(cargo_left()&&(b->trunk_width*b->trunk_depth<a->trunk_width*a->trunk_depth*.85f))continue;float score=d+(c->model==CAR_RV?0:15);if(score<best){best=score;replacement=i;}}
            if(replacement>=0){move_to=replacement;move_cell=move_slot=-1;move_variant=0;move_deadline=game_s+45;move_retry=game_s;nav_reset();return in;}
            if(game_s>=recovery_retry){recovery_retry=game_s+12;ntried=0;stops_left=6;returning=false;}
            status="DEMO  /  LOOKING FOR PARTS WITHOUT ABANDONING BELONGINGS";return in;
        }
    }
    home=sv.home_car;
    if (home >= 0 && cars[home].used) {
        Car *c = &cars[home];
        status = "DEMO  /  RETURNING TO THE CAR";
        if(needed_part(c)<0&&need_now()<0&&recovery_effect<0&&game_s>=road_until-36&&!scout_blocked){
            int full=0,store=-1;for(int j=0;j<PACK_SLOTS;j++)if(pack[j].n){full++;int e=items[pack[j].item].effect;if(e!=E_DRINK&&e!=E_EAT&&e!=E_BATTERY&&e!=E_FUEL&&e!=E_ENGINE&&e!=E_WEAPON)store=j;}
            if(full==PACK_SLOTS&&store>=0&&!(failed_load_mask&(1u<<store))){load_mask|=1u<<store;load_slot=store;load_baseline=survive_demo_placement_commits();load_deadline=game_s+32;carry_until=game_s+.6f;return in;}
        }
        if(retreat_until>game_s){status="DEMO  /  STEPPING AWAY FROM OBSTACLE";if(distance(p->pos,retreat_goal)>.35f)return walk_to(p,retreat_goal);retreat_until=0;nav_reset();}
        if(return_attempt_until<=0)return_attempt_until=game_s+14;
        if((nav_failed&&game_s>=nav.retry)||game_s>=return_attempt_until){return_variant++;return_attempt_until=game_s+10;nav_reset();}
        if(return_variant>=5){
            return_variant=0;retreat_attempt++;return_attempt_until=game_s+14;
            Vector3 road=road_at(road_s(p->pos)+4+(retreat_attempt%4)*3,NULL);
            if(nav_find_escape(p->pos,road,&retreat_goal)){retreat_until=game_s+5;status="DEMO  /  BACKING AWAY TO REPLAN";return walk_to(p,retreat_goal);}
            // Stay with the vehicle and try another approach rather than abandon cargo.
            returning=true;return_attempt_until=game_s+8;action_pause=game_s+2;return in;
        }
        if(scout_blocked){
            float walked=(float)hypot(p->pos.x+world_ox-scout_x,p->pos.z+world_oz-scout_z);
            if(game_s<scout_until||walked<8){
                Vector3 q=road_at(road_s(c->pos)+12,NULL);status="DEMO  /  SCOUTING A CLEAR EXIT ON FOOT";
                if(distance(p->pos,q)>1.0f&&game_s<scout_until+15)return walk_to(p,q);
                if(game_s<scout_until&&distance(p->pos,q)<=1.0f){scout_until=game_s;}
            }
            scout_blocked=false;recovery_cooldown=game_s+5;nav_reset();
        }
        if(c->model==CAR_RV&&(c->trunk_open||c->trunk_angle>.12f)){
            if(hatch_close_until<=0)hatch_close_until=game_s+16;
            if(game_s<hatch_close_until){
                if(c->trunk_open){Vector3 q=rear_point(home);status="DEMO  /  TURNING TO CLOSE THE RV DOOR";if(distance(p->pos,q)>.50f)return walk_to(p,q);survive_demo_close_rv(home,&in);return in;}
                status="DEMO  /  WAITING FOR RV DOOR TO CLOSE";return in;
            }
        }
        Vector3 door=driver_approach(home);
        if(return_variant){const CarModel *m=&car_models[c->model];float sign=m->seat.x>=0?1:-1;float off=((return_variant%2)?1:-1)*((return_variant+1)/2)*.45f;door=nav_ground(Vector3Transform((Vector3){sign*(m->size.x*.5f+.68f),0,m->seat.z+off},car_matrix(c)));}
        if(distance(p->pos,door)<.45f){in.hit=BTN_ENTER;nav_reset();}
        else in=walk_to(p,door);
        return in;
    }
    int replacement = car_near(p->pos, 20);
    if (replacement >= 0 && cars[replacement].driver < 0 && needed_part(&cars[replacement])<0 && cars[replacement].ai!=AI_COP && car_claim(replacement)) return in;
    status = "DEMO  /  TRAVELING ON FOOT";
    return walk_to(p, road_at(road_s(p->pos) + 22, NULL));
}

Input demo_control(void){
    Input in=demo_control_inner();
    // Keep continuous walking, aiming and driving responsive; insert human
    // beats only after an actual discrete interaction.
    if(peds[PLAYER].car<0&&(in.hit&(BTN_USE|BTN_ENTER|BTN_RELOAD|BTN_NEXT)))
        action_pause=fmaxf(action_pause,game_s+frand(.18f,.38f));
    return in;
}
