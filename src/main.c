#include "estate.h"
// Long Road: the frame loop, input, starting and ending trips.
#include "game.h"
#include "ped.h"
#include "rlgl.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef PLATFORM_ANDROID
#include <android/log.h>
#define STARTUP(stage) __android_log_print(ANDROID_LOG_INFO, "LongRoad", "startup: %s", stage)
#else
#define STARTUP(stage) ((void)0)
#endif
#ifdef PLATFORM_WEB
#include <emscripten.h>
#endif

int mode = MODE_TITLE;
bool audio_offline;
float game_s;
uint64_t ticks;
uint32_t world_seed;
WorldKind world_kind, next_world;
int difficulty = DIFF_PEACEFUL;
bool demo_active, want_demo;
const char *const world_names[WORLD_COUNT] = { "LONG ROAD", "METRO GRID", "PINE COUNTRY", "FROSTLINE", "RED MESA" };
const char *const world_ids[WORLD_COUNT] = { "road", "city", "forest", "snow", "mesa" };
bool want_new_game, want_continue, want_quit;
float audio_volume = 1;
float music_volume = .75f;
static uint32_t fresh_seed(void){
    static uint32_t serial;uint32_t entropy=0;
#if !defined(PLATFORM_WEB) && !defined(_WIN32)
    FILE *fp=fopen("/dev/urandom","rb");if(fp){if(fread(&entropy,sizeof entropy,1,fp)!=1)entropy=0;fclose(fp);}
#endif
    uint32_t x=entropy^(uint32_t)time(NULL)^(uint32_t)(GetTime()*1000003)^((++serial)*0x9e3779b9u);
    x^=x>>16;x*=0x7feb352du;x^=x>>15;x*=0x846ca68bu;x^=x>>16;
    char *last=plat_get("last_world_seed");uint32_t prev=last?(uint32_t)strtoul(last,NULL,10):0;free(last);
    if(!x||x==prev||x==world_seed)x=(prev^0xa5a5a5a5u)+serial;
    if(!x||x==prev||x==world_seed)x=prev+1u;if(!x)x=1;
    char buf[32];snprintf(buf,sizeof buf,"%u",x);plat_put("last_world_seed",buf);return x;
}

static uint32_t rng = 0x9e3779b9;

uint32_t rnd(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}

float frand(float a, float b) { return a + (b - a) * (rnd() >> 8) * (1.0f / 16777216.0f); }

void hud_log_stop(const char *name, float km);
void player_init(void);
void render_set_quality(int q);

// ---------------------------------------------------------------- settings

void settings_save(void)
{
    char b[256];
    snprintf(b, sizeof b, "quality=%d\ntilt_steer=%d\ntilt_walk=%d\ntilt_invert=%d\ntilt_sens=%.2f\nvolume=%.2f\ndifficulty=%d\nambience=%d\nvehicle_audio=%d\nfemale_avatar=%d\nmusic=%.2f\n",
             quality, tilt_steer, tilt_walk, tilt_invert, tilt_sens, audio_volume, difficulty, ambience_enabled, vehicle_audio_enabled, female_avatar,music_volume);
    plat_put("settings", b);
}

static void settings_load(void)
{
    char *t = plat_get("settings");
    if (!t) return;
    int q, a, b, c;
    float s, v;
    char *p;
    if ((p = strstr(t, "quality=")) && sscanf(p, "quality=%d", &q) == 1) quality = q < 0 ? 0 : q > 2 ? 2 : q;
    if ((p = strstr(t, "tilt_steer=")) && sscanf(p, "tilt_steer=%d", &a) == 1) tilt_steer = a;
    if ((p = strstr(t, "tilt_walk=")) && sscanf(p, "tilt_walk=%d", &b) == 1) tilt_walk = b;
    if ((p = strstr(t, "tilt_invert=")) && sscanf(p, "tilt_invert=%d", &c) == 1) tilt_invert = c;
    if ((p = strstr(t, "tilt_sens=")) && sscanf(p, "tilt_sens=%f", &s) == 1) tilt_sens = s;
    if ((p = strstr(t, "volume=")) && sscanf(p, "volume=%f", &v) == 1) audio_volume = v;
    if ((p = strstr(t, "difficulty=")) && sscanf(p, "difficulty=%d", &q) == 1 && q >= 0 && q < DIFF_COUNT) difficulty = q;
    if ((p = strstr(t, "\nambience=")) && sscanf(p, "\nambience=%d", &q) == 1) ambience_enabled = q != 0;
    if ((p = strstr(t, "\nvehicle_audio=")) && sscanf(p, "\nvehicle_audio=%d", &q) == 1) vehicle_audio_enabled = q != 0;
    if ((p = strstr(t, "\nfemale_avatar=")) && sscanf(p, "\nfemale_avatar=%d", &q) == 1) female_avatar = q != 0;
    if((p=strstr(t,"\nmusic="))&&sscanf(p,"\nmusic=%f",&v)==1)music_volume=Clamp(v,0,1);
    free(t);
}

// ---------------------------------------------------------------- input

static uint16_t last_held;

static Input read_input(void)
{
    Input in = { 0 };
    if (IsKeyDown(KEY_D) || IsKeyDown(KEY_RIGHT)) in.mx += 1;
    if (IsKeyDown(KEY_A) || IsKeyDown(KEY_LEFT)) in.mx -= 1;
    if (IsKeyDown(KEY_W) || IsKeyDown(KEY_UP)) in.my += 1;
    if (IsKeyDown(KEY_S) || IsKeyDown(KEY_DOWN)) in.my -= 1;
    uint16_t h = 0;
    bool touch = is_touch_device() || GetTouchPointCount() > 0;
    if (!touch) {
        static int settle;
        static bool was_hidden;
        if (IsCursorHidden() != was_hidden) { was_hidden = IsCursorHidden(); settle = 3; }
        Vector2 md = settle > 0 || !IsCursorHidden() ? (Vector2){ 0 } : GetMouseDelta();
        if (settle > 0) settle--;
        in.lx = md.x * 0.0025f;
        in.ly = md.y * 0.0025f;
        if (IsCursorHidden()) {
            if (IsMouseButtonDown(MOUSE_BUTTON_LEFT)) h |= BTN_FIRE;
            if (IsMouseButtonDown(MOUSE_BUTTON_RIGHT)) h |= BTN_AIM;
            if (GetMouseWheelMove() < 0) h |= BTN_NEXT;
            if (GetMouseWheelMove() > 0) h |= BTN_PREV;
        }
    }
    if (IsKeyDown(KEY_SPACE)) h |= BTN_JUMP;
    if (IsKeyDown(KEY_LEFT_SHIFT)) h |= BTN_SPRINT;
    if (IsKeyDown(KEY_F) || IsKeyDown(KEY_ENTER)) h |= BTN_ENTER;
    if (IsKeyDown(KEY_R)) h |= BTN_RELOAD;
    if (IsKeyDown(KEY_Q)) h |= BTN_NEXT;
    if (IsKeyDown(KEY_E)) h |= BTN_USE;
    if (IsKeyDown(KEY_H)) h |= BTN_HORN;
    if (IsKeyDown(KEY_M)) h |= BTN_MAP;
    if (IsKeyDown(KEY_ESCAPE) || IsKeyDown(KEY_P) || IsKeyDown(KEY_BACK)) h |= BTN_PAUSE;
    if (IsKeyDown(KEY_V)) h |= BTN_CAM;
    if (IsKeyDown(KEY_TAB) || IsKeyDown(KEY_I)) h |= BTN_BAG;
    if (IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_C)) h |= BTN_CROUCH;
    if (IsKeyDown(KEY_L)) h |= BTN_LIGHTS;

    if (IsGamepadAvailable(0)) {
        float sx = GetGamepadAxisMovement(0, GAMEPAD_AXIS_LEFT_X), sy = GetGamepadAxisMovement(0, GAMEPAD_AXIS_LEFT_Y);
        if (fabsf(sx) > 0.15f) in.mx = sx;
        if (fabsf(sy) > 0.15f) in.my = -sy;
        float rx = GetGamepadAxisMovement(0, GAMEPAD_AXIS_RIGHT_X), ry = GetGamepadAxisMovement(0, GAMEPAD_AXIS_RIGHT_Y);
        if (fabsf(rx) > 0.12f) in.lx += rx * 3.0f * DT;
        if (fabsf(ry) > 0.12f) in.ly += ry * 2.0f * DT;
        float rt = (GetGamepadAxisMovement(0, GAMEPAD_AXIS_RIGHT_TRIGGER) + 1) * 0.5f;
        float lt = (GetGamepadAxisMovement(0, GAMEPAD_AXIS_LEFT_TRIGGER) + 1) * 0.5f;
        if (peds[PLAYER].car >= 0) { if (rt > 0.05f || lt > 0.05f) in.my = rt - lt; }
        else {
            if (rt > 0.5f) h |= BTN_FIRE;
            if (lt > 0.5f) h |= BTN_AIM;
        }
        if (IsGamepadButtonDown(0, GAMEPAD_BUTTON_RIGHT_FACE_DOWN)) h |= BTN_JUMP;
        if (IsGamepadButtonDown(0, GAMEPAD_BUTTON_RIGHT_FACE_UP)) h |= BTN_ENTER;
        if (IsGamepadButtonDown(0, GAMEPAD_BUTTON_RIGHT_FACE_LEFT)) h |= BTN_RELOAD;
        if (IsGamepadButtonDown(0, GAMEPAD_BUTTON_RIGHT_FACE_RIGHT)) h |= BTN_USE;
        if (IsGamepadButtonDown(0, GAMEPAD_BUTTON_RIGHT_TRIGGER_1)) h |= BTN_NEXT;
        if (IsGamepadButtonDown(0, GAMEPAD_BUTTON_LEFT_TRIGGER_1)) h |= BTN_PREV;
        if (IsGamepadButtonDown(0, GAMEPAD_BUTTON_LEFT_THUMB)) h |= BTN_SPRINT;
        if (IsGamepadButtonDown(0, GAMEPAD_BUTTON_MIDDLE_LEFT)) h |= BTN_BAG;
        if (IsGamepadButtonDown(0, GAMEPAD_BUTTON_MIDDLE_RIGHT)) h |= BTN_PAUSE;
        if (IsGamepadButtonDown(0, GAMEPAD_BUTTON_RIGHT_THUMB)) h |= BTN_CAM;
        if (IsGamepadButtonDown(0, GAMEPAD_BUTTON_LEFT_FACE_UP)) h |= BTN_LIGHTS;
        if (IsGamepadButtonDown(0, GAMEPAD_BUTTON_LEFT_FACE_DOWN)) h |= BTN_HORN;
    }
    in.held = h;
    return in;
}

// ---------------------------------------------------------------- trips

void respawn(Vector3 at)
{
    Ped *p = &peds[PLAYER];
    p->pos = at;
    p->vel = (Vector3){ 0 };
    p->health = 100;
    p->state = PS_IDLE;
    weapon_stow();
    mode = MODE_PLAY;
}

static Vector3 stop_local(const Stop *s, float x, float z)
{
    float c = cosf(s->yaw), sn = sinf(s->yaw);
    Vector3 p = { s->p.x + x * c + z * sn, 0, s->p.z - x * sn + z * c };
    p.y = ground_y(p.x, p.z);
    return p;
}

void new_game(uint32_t seed)
{
    world_seed = seed;
    rng = seed * 2654435761u + 1;
    memset(cars, 0, sizeof cars);
    for (int i = 0; i < MAX_PEDS; i++) peds[i].used = false;
    peds[PLAYER].health = 100;
    raiders_reset();
    fx_reset();
    world_flags_clear();
    STARTUP("loading item data");data_load();
    STARTUP("resetting survival state");survive_reset(seed);
    STARTUP("building world");world_build(seed);
    // start on the road, beside the first gas station
    Vector3 dir;
    Vector3 at = road_at(world_start_s(), &dir);
    peds[PLAYER].pos = at;
    player_init();
    wardrobe_apply();
    STARTUP("streaming initial world");world_stream_all();
    int gas = -1;
    for (int i = 0; i < MAX_STOPS; i++) if (stops[i].used && stops[i].kind == STOP_GAS && stops[i].km < 0.6f) gas = i;
    float yaw = atan2f(dir.x, dir.z);
    Vector3 car_at = Vector3Add(at, (Vector3){ dir.z * (world_kind == WORLD_CITY ? 2 : -6), 0, dir.x * 6 });
    float car_yaw = yaw;
    if (gas >= 0) {
        Stop *s = &stops[gas];
        car_at = stop_local(s, -4.0f, 3.2f);
        car_yaw = s->yaw + PI * 0.5f;
        peds[PLAYER].pos = stop_local(s, 0.8f, 3.2f);
        peds[PLAYER].yaw = s->yaw - PI * 0.5f;
        if(demo_active){
            // RV is much longer than the original wagon. Spawn in the open forecourt,
            // away from pump islands and posts, with its nose pointed at the road.
            Vector3 heading;float station_s=road_s(s->p);
            car_at=road_at(station_s+22,&heading);car_yaw=atan2f(heading.x,heading.z);
            car_at=Vector3Add(car_at,(Vector3){-heading.z*2.0f,0,heading.x*2.0f});
            peds[PLAYER].pos=Vector3Add(car_at,(Vector3){-heading.x*4.9f-heading.z*1.6f,0,-heading.z*4.9f+heading.x*1.6f});peds[PLAYER].yaw=car_yaw;
        }
        hud_log_stop(s->name, 0);
        s->visited = true;
        world_set_flag(world_key(s->seg, 15, 0));
    }
    int ci = car_spawn(demo_active?CAR_RV:CAR_WAGON, car_at, car_yaw, AI_NONE);
    if (ci >= 0) {
        Car *c = &cars[ci];
        c->fuel = c->fuel_max * 0.55f;
        c->engine = 88; c->battery = 90; c->radiator = 80;
        for (int w = 0; w < 4; w++) c->tire[w] = 80 + w * 3;
        c->paint = (Color){ 176, 96, 52, 255 };
        c->owned = true;
        sv.home_car = ci;
        if(demo_active&&c->model==CAR_RV)survive_demo_furnish_rv(ci);
    }
    peds[PLAYER].pos.y = ground_y(peds[PLAYER].pos.x, peds[PLAYER].pos.z);
    extern float cam_yaw;
    cam_yaw = peds[PLAYER].yaw;
    day_hours = 8.0f;
    game_s = 0;
    ticks = 0;
    weapon_stow();
}

static void tick(const Input *in)
{
    world_tick(DT);
    peds_tick(in, DT);
    cars_tick(DT);
    combat_tick(in, DT);
    raiders_tick(DT);
    survive_tick(DT);
    fx_tick(DT);
    audio_tick(DT);
    camera_update(in, DT);
    if(demo_active&&(in->hit&BTN_USE))survive_interact();
    day_hours += DT / 60.0f;
    if (day_hours >= 24) day_hours -= 24;
    game_s += DT;
    ticks++;
    // far from the origin: shift everything back, the world keeps its true position
    Vector3 f = peds[PLAYER].car >= 0 ? cars[peds[PLAYER].car].pos : peds[PLAYER].pos;
    if (world_kind != WORLD_CITY && (fabsf(f.x) > 2500 || fabsf(f.z) > 2500)) {
        Vector3 d = { roundf(f.x / 256) * 256, 0, roundf(f.z / 256) * 256 };
        world_rebase(d);
    }
}

// ---------------------------------------------------------------- the frame

static Input pending;
static float acc;
static float title_t;
static bool dead_handled;

static void title_camera(float dt)
{
    title_t += dt;
    Ped *p = &peds[PLAYER];
    Vector3 c = sv.home_car >= 0 && cars[sv.home_car].used ? cars[sv.home_car].pos : p->pos;
    // swing slowly on the road side of the station, never through the buildings
    float base = 0;
    for (int i = 0; i < MAX_STOPS; i++) if (stops[i].used && stops[i].km < 0.6f) base = stops[i].yaw;
    float a = base + 0.75f * sinf(title_t * 0.05f);
    cam.position = (Vector3){ c.x + sinf(a) * 15, c.y + 4.2f, c.z + cosf(a) * 15 };
    cam.position.y = fmaxf(cam.position.y, ground_y(cam.position.x, cam.position.z) + 2.5f);
    cam.target = (Vector3){ c.x, c.y + 1.2f, c.z };
    cam.up = (Vector3){ 0, 1, 0 };
    cam.fovy = 52;
}

static void start_play(void)
{
    mode = MODE_PLAY;
    ui_screen = UI_NONE;
    dead_handled = false;
    tilt_calibrate();
    acc = 0;
    memset(&pending, 0, sizeof pending);
    // a few quiet ticks so the camera and the people settle
    Input none = { 0 };
    for (int i = 0; i < 4; i++) tick(&none);
}

static void frame(void)
{
    Input now = read_input();
    hud_touch_update(&now, GetScreenWidth(), GetScreenHeight());
    now.hit = now.held & ~last_held;
    last_held = now.held;
    hud_input(&now);
    if (demo_active && ui_screen == UI_LOOT) {
        // Demo never bulk-loots a dialog.
        ui_screen = UI_NONE;
        loot_ci = -1;
    }
    if (demo_active && (ui_screen == UI_CAR || ui_screen == UI_TRADE)) ui_screen = UI_NONE;

    if (demo_active && mode == MODE_TITLE) demo_active = false;
    if (want_demo) {
        want_demo = false;
        demo_active = true;
        world_kind = next_world;
        new_game(fresh_seed());
        demo_reset();
        start_play();
        hud_big("Autoplay demo", 3);
    }
    if (want_new_game) {
        want_new_game = false;
        demo_active = false;
        world_kind = next_world;
        new_game(fresh_seed());
        start_play();
        if (!game_save()) hud_msg("Could not save this trip", 3);
        hud_big(world_names[world_kind], 3);
    }
    if (want_continue) {
        want_continue = false;
        demo_active = false;
        WorldKind previous = world_kind;
        world_kind = next_world;
        if (game_load()) start_play();
        else { world_kind = previous; hud_big("That save could not be read", 3); }
    }

    if (mode == MODE_TITLE) {
        title_camera(GetFrameTime());
        world_tick(0);
        fx_tick(GetFrameTime() * 0.5f);
        audio_tick(GetFrameTime());
        if (IsCursorHidden()) EnableCursor();
    } else {
        pending.mx = now.mx; pending.my = now.my; pending.held = now.held;
        pending.lx += now.lx; pending.ly += now.ly; pending.hit |= now.hit;
        acc += fminf(GetFrameTime(), 0.1f);
        bool paused = ui_screen != UI_NONE;
        if (paused) {
            acc = 0;
            pending.lx = pending.ly = 0;
            pending.hit = 0;
            audio_tick(0);
        }
        while (acc >= DT && ui_screen == UI_NONE) {
            Input bot = demo_active && mode == MODE_PLAY ? demo_control() : pending;
            tick(&bot);
            pending.lx = pending.ly = 0;
            pending.hit = 0;
            acc -= DT;
        }
        if(mode==MODE_DEAD&&!dead_handled&&survive_checkpoint_respawn()){
            ui_screen=UI_NONE;acc=0;memset(&pending,0,sizeof pending);
            if(demo_active)demo_recover();
            else game_save();
        }
        if (mode == MODE_DEAD && !dead_handled) {
            dead_handled = true;
            if (demo_active) { want_demo = true; next_world = world_kind; }
            else game_delete_save();
            int best = 0;
            char *t = plat_get("best_km");
            if (t) { best = atoi(t); free(t); }
            if (!demo_active && (int)(sv.km * 10) > best) { char b[32]; snprintf(b, sizeof b, "%d", (int)(sv.km * 10)); plat_put("best_km", b); }
        }
        // the mouse is captured while driving or walking, freed in menus
        bool want_cursor = paused || mode == MODE_DEAD || is_touch_device();
        if (want_cursor && IsCursorHidden()) EnableCursor();
#if defined(PLATFORM_DESKTOP)
        if (!want_cursor && !IsCursorHidden() && IsWindowFocused()) DisableCursor();
#else
        if (!want_cursor && !IsCursorHidden() && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) DisableCursor();
#endif
    }
#if defined(PLATFORM_DESKTOP)
    if (IsKeyPressed(KEY_F11)) ToggleBorderlessWindowed();
#endif

    audio_service();
    BeginDrawing();
    render_frame(GetScreenWidth(), GetScreenHeight());
    hud_draw(GetScreenWidth(), GetScreenHeight());
    EndDrawing();
    audio_service();
#ifdef PLATFORM_ANDROID
    static bool first_frame;
    if (!first_frame) { first_frame = true; STARTUP("first frame rendered"); }
#endif
}

// ---------------------------------------------------------------- headless shots for testing: --shot file --at seconds

static void shot(const char *path)
{
    Image img = LoadImageFromScreen();
    ExportImage(img, path);
    UnloadImage(img);
}

int main(int argc, char **argv)
{
    uint32_t seed = 0;
    int w = 1280, h = 720;
    const char *shot_path = NULL, *script = NULL;
    float shot_at = 5, t_hours = -1, t_km = 0;
    const char *t_weather = NULL, *t_ui = NULL;
    int t_quality = -1;
    bool t_touch = false;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : "";
        if (!strcmp(a, "--seed")) { seed = (uint32_t)atoi(v); i++; }
        else if (!strcmp(a, "--size")) { sscanf(v, "%dx%d", &w, &h); i++; }
        else if (!strcmp(a, "--shot")) { shot_path = v; i++; }
        else if (!strcmp(a, "--at")) { shot_at = (float)atof(v); i++; }
        else if (!strcmp(a, "--play")) script = v[0] && v[0] != '-' ? (i++, v) : "drive";
        else if (!strcmp(a, "--quality")) { t_quality = atoi(v); i++; }
        else if (!strcmp(a, "--hours")) { t_hours = (float)atof(v); i++; }
        else if (!strcmp(a, "--km")) { t_km = (float)atof(v); i++; }
        else if (!strcmp(a, "--world")) {
            for (int k = 0; k < WORLD_COUNT; k++) if (!strcmp(v, world_ids[k])) world_kind = k;
            i++;
        }
        else if (!strcmp(a, "--weather")) { t_weather = v; i++; }
        else if (!strcmp(a, "--ui")) { t_ui = v; i++; }
        else if (!strcmp(a, "--touch")) t_touch = true;
    }
    STARTUP("native entry");
    unsigned flags = FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT;
#if defined(PLATFORM_ANDROID)
    flags = FLAG_FULLSCREEN_MODE | FLAG_VSYNC_HINT;
#endif
    SetConfigFlags(flags);
    SetTraceLogLevel(LOG_WARNING);
    STARTUP("initializing window");
    InitWindow(w, h, "Long Road");
    if (!IsWindowReady()) { STARTUP("window initialization failed"); return 1; }
    STARTUP("loading settings");
    settings_load();
    if (t_quality >= 0) quality = t_quality;
    SetExitKey(KEY_NULL);
    SetTargetFPS(shot_path ? 0 : 60);
    STARTUP("platform services");
    platform_init();
    STARTUP("procedural meshes");
    assets_load();
    STARTUP("renderer");
    render_init();
    STARTUP("audio");
    audio_init();
    // new_game loads built-in data and mods; do not scan them twice on startup.
    STARTUP("world generation");
    uint32_t initial_seed=seed?seed:fresh_seed();
#ifdef PLATFORM_ANDROID
    __android_log_print(ANDROID_LOG_INFO,"LongRoad","world seed: %u",initial_seed);
#endif
    new_game(initial_seed);
    mode = MODE_TITLE;
    STARTUP("title ready");

    if (shot_path) {
        // test mode: optionally play, then save a frame
        bool play = script != NULL;
        if (play) start_play();
        if(play && !strcmp(script,"inspect") && (survive_object_test()!=0||survive_fluid_test()!=0||survive_part_test()!=0)){fprintf(stderr,"Object handling self-test failed\n");return 2;}
        if(play&&!strcmp(script,"inspect")){
            const char *ids[]={"solar_panel","frying_pan","coffee_pot","rv_ladder","rv_wall_cabinet","music_player","fake_plant_1","paint_blue","watermelon_seed"};
            for(int j=0;j<(int)(sizeof ids/sizeof *ids);j++)if(item_find(ids[j])<0){fprintf(stderr,"Missing reference item %s\\n",ids[j]);return 2;}
            fprintf(stderr,"Expanded item catalog PASS: %d items\\n",nitems);
        }
        if(play && (!strcmp(script,"cockpit") || !strcmp(script,"inspect"))) {
            for(int i=0;i<CAR_MODELS;i++) if(i!=CAR_RAIDER && (!car_models[i].cabin_glass.vaoId || !car_models[i].door[0].vaoId || !car_models[i].door[1].vaoId || !car_models[i].steering_wheel.vaoId)) {fprintf(stderr,"Missing interior mesh %d\n",i);return 2;}
            if(sv.home_car<0) return 2;
            Ped *p=&peds[PLAYER];Car *c=&cars[sv.home_car];
            if(!strcmp(script,"cockpit")){p->car=sv.home_car;p->state=PS_IN_CAR;c->driver=PLAYER;pv[PLAYER].sit=1;p->pos=c->pos;}
            else {c->handbrake=true;c->door_open[0]=true;c->door_angle[0]=1.22f;c->trunk_open=true;c->trunk_angle=1.35f;}

        }
        if(play&&!strcmp(script,"inspect")&&world_kind!=WORLD_CITY){
            int checked=0;for(int i=0;i<MAX_CONTS;i++)if(conts[i].used){Vector3 doorway;bool inside=false;if(world_loot_room(i,peds[PLAYER].pos,&doorway,&inside)){
                bool in_door=false;if(!world_loot_room(i,doorway,NULL,&in_door)||!in_door){fprintf(stderr,"Room entry regression failed\\n");return 2;}checked++;
            }}
            if(!checked){fprintf(stderr,"Room entry regression: no generated rooms found\\n");return 2;}
            fprintf(stderr,"Room entry regression PASS: %d indoor containers mapped\\n",checked);
        }
        if(play&&!strcmp(script,"inspect")){
            Slot saved[PACK_SLOTS];memcpy(saved,pack,sizeof saved);float fire=sv.camp_fire;Vector3 old=sv.camp_p;int beans=item_find("beans"),hot=item_find("hot_beans"),recipe=-1;
            for(int i=0;i<nrecipes;i++)if(!strcmp(recipes[i].id,"warm_beans"))recipe=i;
            memset(pack,0,sizeof saved);pack[0]=(Slot){beans,1};sv.camp_fire=60;sv.camp_p=peds[PLAYER].pos;
            if(recipe<0||hot<0||!recipe_make(recipe)||pack_count(beans)!=0||pack_count(hot)!=1){fprintf(stderr,"Cooking regression failed\\n");return 2;}
            memcpy(pack,saved,sizeof saved);sv.camp_fire=fire;sv.camp_p=old;fprintf(stderr,"Cooking regression PASS\\n");
        }
        if(play&&!strcmp(script,"rv_recovery")){
            demo_active=true;new_game(seed?seed:42);start_play();
            int ci=sv.home_car;Ped *p=&peds[PLAYER];
            if(!survive_rv_checkpoint()){fprintf(stderr,"Missing RV sleeping bag\n");return 2;}
            if(!demo_parking_regression()){fprintf(stderr,"Roadside parking geometry regression failed\n");return 2;}
            fprintf(stderr,"Roadside parking geometry regression PASS\n");
            p->health=100;car_player_impact(40,(Vector3){12,5,0},-1);
            if(p->health<=0||p->health>=100||mode==MODE_DEAD){fprintf(stderr,"Impact survival failed\n");return 2;}
            p->health=12;car_player_impact(40,(Vector3){12,5,0},-1);
            if(p->health<=0||mode==MODE_DEAD){fprintf(stderr,"Low-health impact survival failed\n");return 2;}
            sv.km=7;unsigned seed_before=world_seed;Slot old[CARGO_SLOTS];memcpy(old,cargo,sizeof old);
            ped_damage(PLAYER,1000,(Vector3){0},-1,-1);
            if(!survive_checkpoint_respawn()||ped_rv_inside()!=ci||p->health<=0||world_seed!=seed_before||sv.km!=7||memcmp(old,cargo,sizeof old)){fprintf(stderr,"RV checkpoint recovery failed\n");return 2;}
            fprintf(stderr,"RV collision and checkpoint regression PASS\n");CloseWindow();return 0;
        }
        bool trip_test=play&&!strcmp(script,"trip");float trip_start=0;int trip_exits=0;bool trip_in=false;
        if(trip_test){demo_active=true;new_game(seed?seed:42);start_play();demo_reset();Ped *p=&peds[PLAYER];Car *c=&cars[sv.home_car];p->car=sv.home_car;p->state=PS_IN_CAR;c->driver=PLAYER;pv[PLAYER].sit=1;p->pos=c->pos;trip_start=road_s(c->pos);trip_in=true;camera_update(&(Input){0},DT);}
        bool escape_test=play&&!strcmp(script,"escape");
        bool nav_test=play&&(!strcmp(script,"navigation")||escape_test);
        Vector3 nav_goal={0};float nav_max_side=0;int nav_bad=0;
        if(nav_test){
            Car *c=&cars[sv.home_car];Ped *p=&peds[PLAYER];
            Vector3 d,at=road_at(world_start_s()+70,&d);
            c->pos.x=at.x;c->pos.z=at.z;c->pos.y=ground_y(at.x,at.z)+.7f;
            c->rot=QuaternionFromAxisAngle((Vector3){0,1,0},atan2f(d.x,d.z));c->vel=(Vector3){0};c->handbrake=true;
            float half=car_models[c->model].size.z*.5f;
            p->pos=Vector3Transform((Vector3){0,0,-half-(escape_test?.37f:1.0f)},car_matrix(c));p->pos.y=ground_y(p->pos.x,p->pos.z);p->vel=(Vector3){0};
            nav_goal=Vector3Transform((Vector3){0,0,half+1.0f},car_matrix(c));nav_goal.y=ground_y(nav_goal.x,nav_goal.z);
            world_stream_all();demo_active=true;camera_update(&(Input){0},DT);
        }
        bool loop_test=play&&!strcmp(script,"loading");
        bool stack_test=play&&!strcmp(script,"stack");
        bool startup_test=play&&!strcmp(script,"startup_sort");
        if(startup_test){demo_active=true;new_game(seed?seed:42);start_play();demo_reset();}
        bool startup_entered=false;float startup_deep=0;
        bool interior_test=play&&!strcmp(script,"interior");
        if(interior_test){
            demo_active=true;new_game(seed?seed:42);start_play();
            int ci=sv.home_car;Car *c=&cars[ci];Ped *p=&peds[PLAYER];const CarModel *m=&car_models[c->model];
            survive_demo_placement_fixture();
            c->vel=(Vector3){0};c->handbrake=true;c->trunk_open=true;c->trunk_angle=1.35f;
            p->pos=Vector3Transform((Vector3){0,0,-m->size.z*.5f-1.1f},car_matrix(c));p->pos.y=ground_y(p->pos.x,p->pos.z);
            extern float cam_yaw,cam_pitch;Vector3 fw=car_fwd(c);cam_yaw=atan2f(fw.x,fw.z);cam_pitch=0;
            Input in={.hit=BTN_ENTER,.held=BTN_ENTER};peds_tick(&in,DT);
            for(int j=0;j<75;j++)peds_tick(&(Input){0},DT);
            if(ped_rv_inside()!=ci){fprintf(stderr,"RV entry regression failed\\n");return 2;}
            Vector3 q=p->pos;for(int j=0;j<28;j++)peds_tick(&(Input){.my=.6f},DT);
            if(Vector3Distance(p->pos,q)<.15f){fprintf(stderr,"RV interior movement failed\\n");return 2;}
            for(int j=0;j<45;j++)peds_tick(&(Input){.my=-.6f},DT);
            if(ped_rv_inside()==ci)peds_tick(&in,DT);
            for(int j=0;j<75;j++)peds_tick(&(Input){0},DT);
            if(ped_rv_inside()>=0||ped_rv_busy()){fprintf(stderr,"RV exit regression failed\\n");return 2;}
            fprintf(stderr,"RV interior regression PASS: entered, walked and exited\\n");
            camera_update(&(Input){0},DT);
        }
        bool organize_test=play&&!strcmp(script,"organize");
        bool placement_test=play&&(!strcmp(script,"placement")||loop_test||stack_test||organize_test);
        if(organize_test){demo_active=true;new_game(seed?seed:42);start_play();if(!survive_demo_layout_regression()){fprintf(stderr,"RV layout regression failed\n");return 2;}fprintf(stderr,"RV layout regression PASS\n");}
        int placement_test_frames=0,placement_look_ticks=0;
        if(placement_test){
            if(sv.home_car<0)return 2;
            Car *c=&cars[sv.home_car];Ped *p=&peds[PLAYER];
            Vector3 d,at=road_at(world_start_s()+70,&d);
            c->pos.x=at.x;c->pos.z=at.z;c->pos.y=ground_y(at.x,at.z)+.7f;
            c->rot=QuaternionFromAxisAngle((Vector3){0,1,0},atan2f(d.x,d.z));
            c->vel=(Vector3){0};c->handbrake=true;c->trunk_open=true;c->trunk_angle=1.35f;
            p->pos=Vector3Transform((Vector3){0,0,-car_models[c->model].size.z*.5f-1.1f},car_matrix(c));
            p->pos.y=ground_y(p->pos.x,p->pos.z);p->vel=(Vector3){0};
            extern float cam_yaw,cam_pitch;cam_yaw=atan2f(d.x,d.z)+1.0f;cam_pitch=-.1f;
            world_stream_all();demo_active=true;survive_demo_placement_fixture();
            if(stack_test){pack[0]=(Slot){item_find("cash"),30};}
            if(organize_test){pack[0]=(Slot){item_find("water"),2};pack[1]=(Slot){item_find("beans"),2};pack[2]=(Slot){item_find("toolkit"),1};}
            camera_update(&(Input){0},DT);
            if(loop_test){
                // The loading test must exercise a stowable stack, not the sole
                // emergency drink which the survival policy intentionally retains.
                pack[0]=(Slot){item_find("toolkit"),1};
                sv.food=sv.water=100;
                c->trunk_open=false;c->trunk_angle=0;demo_reset();
            }
        }
        if (t_hours >= 0) day_hours = t_hours;
        if (t_km > 0 && sv.home_car >= 0) {
            Car *c = &cars[sv.home_car];
            Vector3 d;
            Vector3 at = road_at(world_start_s() + t_km * 1000, &d);
            at = Vector3Add(at, (Vector3){ -d.z * 1.85f, 1.0f, d.x * 1.85f });
            c->pos = at; c->rot = QuaternionFromAxisAngle((Vector3){ 0, 1, 0 }, atan2f(d.x, d.z)); c->vel = Vector3Scale(d, 15);
            Ped *p = &peds[PLAYER];
            p->car = sv.home_car; p->state = PS_IN_CAR; c->driver = PLAYER; pv[PLAYER].sit = 1; p->pos = at;
            sv.km = t_km;
            world_stream_all();
        }
        if (t_weather) {
            extern void weather_force(const char *w);
            weather_force(t_weather);
        }
        if (t_touch) { extern bool touch_force; touch_force = true; }
        if (getenv("LONGROAD_AMBUSH")) { sv.km = 20; raiders_ambush(); weapon_give(W_SHOTGUN); }
        int frames = (int)(shot_at * 60);
        for (int f = 0; f < frames && !WindowShouldClose(); f++) {
            Input in = { 0 };
            if (play) {
                if (!strcmp(script, "drive")) {
                    if (peds[PLAYER].car < 0 && f % 30 == 0 && f < 300) in.held |= BTN_ENTER, in.hit |= BTN_ENTER;
                    if (peds[PLAYER].car >= 0) {
                        // drive back to the road, then follow it on the right-hand lane
                        Car *c = &cars[peds[PLAYER].car];
                        float s;
                        float off = road_offset(c->pos.x, c->pos.z, &s);
                        Vector3 d;
                        Vector3 aim = road_at(s + 18, &d);
                        aim = Vector3Add(aim, (Vector3){ d.z * -1.8f, 0, -d.x * -1.8f });
                        Vector3 to = Vector3Subtract(aim, c->pos);
                        Vector3 cf = car_fwd(c);
                        float err = atan2f(to.x, to.z) - atan2f(cf.x, cf.z);
                        while (err > PI) err -= 2 * PI;
                        while (err < -PI) err += 2 * PI;
                        in.mx = Clamp(-err * 2.0f, -1, 1);
                        in.my = car_kmh(c) < 70 ? 1 : 0.2f;
                        (void)off;
                    }
                } else if(nav_test){
                    in=demo_nav_walk(nav_goal);
                } else if(placement_test){
                    if(organize_test){int n=survive_demo_placement_commits();if(n<3)survive_demo_store(sv.home_car,n,&in);}
                    else if(!survive_demo_placement_commits()){if(loop_test)in=demo_control();else survive_demo_store(sv.home_car,0,&in);}
                    if(fabsf(in.lx)+fabsf(in.ly)>.001f)placement_look_ticks++;
                } else if(trip_test||startup_test){
                    in=demo_control();
                    if(startup_test&&ped_rv_inside()==sv.home_car){startup_entered=true;const CarModel *m=&car_models[cars[sv.home_car].model];Vector3 q=Vector3Transform(peds[PLAYER].pos,MatrixInvert(car_matrix(&cars[sv.home_car])));startup_deep=fmaxf(startup_deep,q.z-(m->trunk_center.z-m->trunk_depth*.5f));}
                } else if (!strcmp(script, "demo")) {
                    demo_active = true;
                    if (f == 0) demo_reset();
                    if (ui_screen == UI_LOOT) { ui_screen = UI_NONE; loot_ci = -1; }
                    in = demo_control();
                } else if (!strcmp(script, "walk")) {
                    in.my = f > 60 ? 0.8f : 0;
                }
                tick(&in);
                if(trip_test){bool inside=peds[PLAYER].car>=0;if(trip_in&&!inside){trip_exits++;fprintf(stderr,"Trip exit at %.1f m, status=%s hp=%.1f water=%.1f food=%.1f fuel=%.1f\\n",road_s(cars[sv.home_car].pos)-trip_start,demo_status(),peds[PLAYER].health,sv.water,sv.food,cars[sv.home_car].fuel);}trip_in=inside;}
                if(nav_test){Vector3 p=peds[PLAYER].pos,q=Vector3Transform(p,MatrixInvert(car_matrix(&cars[sv.home_car])));nav_max_side=fmaxf(nav_max_side,fabsf(q.x));if(!demo_nav_clear(p,.30f))nav_bad++;}
                if(placement_test&&survive_demo_placement_commits()&&placement_test_frames<8){fprintf(stderr,"Placement committed before preview frames\n");return 2;}
            } else { title_camera(DT); world_tick(0); }
            if (t_touch) { Input dummy = { 0 }; hud_touch_update(&dummy, GetScreenWidth(), GetScreenHeight()); }
            if (f % (trip_test?120:4) == 0 || f == frames - 1) {
                BeginDrawing();
                render_frame(GetScreenWidth(), GetScreenHeight());
                hud_draw(GetScreenWidth(), GetScreenHeight());
                if(placement_test&&survive_demo_preview_frames()>0){
                    placement_test_frames++;
                    if(placement_test_frames==8)shot(shot_path);
                }
                EndDrawing();
            }
            if(placement_test&&survive_demo_placement_commits()>=(organize_test?3:1))break;
            if(nav_test&&Vector3Distance(peds[PLAYER].pos,nav_goal)<.35f)break;
            if(trip_test&&road_s(cars[sv.home_car].pos)-trip_start>250)break;
            if(startup_test&&startup_entered&&startup_deep>1.2f&&survive_demo_placement_commits()>=2)break;
        }
        if(startup_test){if(!startup_entered||startup_deep<1.2f||survive_demo_placement_commits()<2){fprintf(stderr,"Startup organization failed: entered=%d depth=%.2f commits=%d\\n",startup_entered,startup_deep,survive_demo_placement_commits());return 2;}fprintf(stderr,"Startup organization PASS: depth %.2f, %d physical placements\\n",startup_deep,survive_demo_placement_commits());}
        if(trip_test){float progress=road_s(cars[sv.home_car].pos)-trip_start;if(progress<250||trip_exits>1){fprintf(stderr,"Trip regression failed: progress=%.1f exits=%d\\n",progress,trip_exits);return 2;}fprintf(stderr,"Trip regression PASS: progress=%.1f exits=%d\\n",progress,trip_exits);}
        if(nav_test){
            float left=Vector3Distance(peds[PLAYER].pos,nav_goal);
            if(left>.40f||nav_bad||nav_max_side<car_models[cars[sv.home_car].model].size.x*.5f+.30f){fprintf(stderr,"Navigation regression failed: distance=%.2f blocked=%d side=%.2f\n",left,nav_bad,nav_max_side);return 2;}
            fprintf(stderr,"Navigation regression PASS: %s, no overlap, side=%.2f\n",escape_test?"escaped safety margin and walked around car":"walked around car",nav_max_side);
        }
        if(placement_test){
            int count=0;for(int j=0;j<CARGO_SLOTS;j++)count+=cargo[j].n;
            if(organize_test){if(survive_demo_placement_commits()!=3||count!=5||pack[0].n||pack[1].n||pack[2].n){fprintf(stderr,"RV organization regression failed: commits=%d items=%d\\n",survive_demo_placement_commits(),count);return 2;}fprintf(stderr,"RV organization regression PASS: three physical stacks, five units\\n");CloseWindow();return 0;}
            if(survive_demo_placement_commits()!=1||placement_test_frames<8||placement_look_ticks<10||pack[0].n!=0||count!=(stack_test?30:1)||(loop_test&&survive_demo_pickups()!=1)){fprintf(stderr,"Placement regression failed: commits=%d previews=%d look=%d held=%d cargo=%d\n",survive_demo_placement_commits(),placement_test_frames,placement_look_ticks,pack[0].n,count);return 2;}
            fprintf(stderr,"Placement regression PASS: %d preview frames and %d look ticks before one USE confirmation; physical pickups=%d\n",placement_test_frames,placement_look_ticks,survive_demo_pickups());
            if(stack_test)fprintf(stderr,"Stack regression PASS: 30 cash in one placement\\n");
            CloseWindow();return 0;
        }
        if(play && !strcmp(script,"inspect")) {
            Car *c=&cars[sv.home_car];Matrix m=car_matrix(c);
            cam.position=Vector3Transform((Vector3){3.7f,2.25f,-3.6f},m);
            cam.target=Vector3Transform((Vector3){0,1,-.45f},m);cam.fovy=60;
            c->door_open[0]=true;c->door_angle[0]=1.22f;c->trunk_open=true;c->trunk_angle=1.35f;
        }
        BeginDrawing();
        render_frame(GetScreenWidth(), GetScreenHeight());
        hud_draw(GetScreenWidth(), GetScreenHeight());
        if (t_ui) {
            static const char *names[] = { "none", "pack", "craft", "car", "trade", "map", "pause", "settings", "mods", "title", "dead", "help", "loot", "worlds" };
            for (int k = 0; k < (int)(sizeof names / sizeof *names); k++) if (!strcmp(t_ui, names[k])) ui_screen = k;
            if (ui_screen == UI_CAR) car_view = sv.home_car;
            if (ui_screen == UI_TRADE) { for (int k = 1; k < MAX_PEDS; k++) if (peds[k].used) { trade_open(k); break; } }
            if (ui_screen == UI_LOOT) { cont_drop(peds[PLAYER].pos, CT_CORPSE); for (int k = MAX_CONTS - 1; k >= 0; k--) if (conts[k].used && conts[k].kind == CT_CORPSE) { conts[k].searched = false; extern int loot_force(int); loot_force(k); break; } }
            hud_draw(GetScreenWidth(), GetScreenHeight());
            hud_draw(GetScreenWidth(), GetScreenHeight());
        }
        rlDrawRenderBatchActive();
        {
            Ped *p = &peds[PLAYER];
            fprintf(stderr, "player %.1f %.1f %.1f state %d car %d | cam %.1f %.1f %.1f -> %.1f %.1f %.1f | ground %.2f\n", p->pos.x, p->pos.y, p->pos.z, p->state, p->car,
                    cam.position.x, cam.position.y, cam.position.z, cam.target.x, cam.target.y, cam.target.z, ground_y(p->pos.x, p->pos.z));
            if (p->car >= 0) { Car *c = &cars[p->car]; Vector3 f = car_fwd(c); fprintf(stderr, "car %.1f %.1f %.1f fwd %.2f %.2f %.2f v %.1f fuel %.1f stalled %d\n", c->pos.x, c->pos.y, c->pos.z, f.x, f.y, f.z, car_speed(c), c->fuel, c->stalled); }
        }
        if(play && !strcmp(script,"cockpit") && !camera_cockpit()) {fprintf(stderr,"Cockpit camera not active\n");return 2;}
        shot(shot_path);
        EndDrawing();
        CloseWindow();
        return 0;
    }

#ifdef PLATFORM_WEB
    emscripten_set_main_loop(frame, 0, 1);
#else
    while (!WindowShouldClose() && !want_quit) frame();
    if (mode == MODE_PLAY) game_save();
    CloseWindow();
#endif
    return 0;
}
