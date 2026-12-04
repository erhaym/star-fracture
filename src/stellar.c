#include <SDL.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GAME_TITLE "Stellar"

enum { MENU_SCALE = 2, MENU_WIDTH = 640*MENU_SCALE, MENU_HEIGHT = 360*MENU_SCALE,
       MAX_PIXELS = 1280*720,
       LAT = 18, LON = 32, STAR_COUNT = 1600 };
static int WIDTH = 640, HEIGHT = 360;
static const float pi = 3.14159265359f;
static float focal = 269.3333f;
static const float max_yaw_rate = 1.52f, max_pitch_rate = 1.30f, max_roll_rate = 2.35f;
static const float boost_acceleration = 245.0f;
static const float near_plane = 0.35f;
static const uint32_t void_color = 0xff030408;

typedef struct { float x, y, z; } Vec;
typedef struct { Vec eye, right, up, forward; } Camera;
typedef struct { Vec offset, velocity; } ChaseMotion;
typedef struct { float x, y, inv_z; } Screen;
typedef struct { Vec center; float radius; const char *name; uint32_t colors[4]; } Planet;
typedef struct { Vec offset; float span; uint32_t color; } Star;
typedef struct { Vec direction; unsigned r, g, b; } SkyGrain;
enum { SPEED_SAMPLES = 32 };
enum { MISSILE_CAPACITY = 12, MISSILE_SLOTS = 24 };
enum { MISSILE_FREE, MISSILE_FLYING, MISSILE_IMPACT };
static const float reload_seconds = 1.1f;
typedef struct { Vec pos, velocity; float age; int state; } Missile;
enum { ENEMY_SLOTS = 8, DOGFIGHT_ENEMY_LIMIT = 4, HOSTILE_SHOT_SLOTS = 24 };
typedef struct {
    Vec pos, velocity;
    float remaining, phase, cooldown;
    Vec break_direction, heading;
    float break_time, bank, pursuit_time;
} Enemy;
typedef struct { Vec pos, velocity; float remaining; } HostileShot;
typedef struct { Vec pos; float started; bool active; } EnemyBlast;
enum { ASTRONAUT_SLOTS = 4 };
typedef struct { Vec pos, velocity; float remaining, spin; } Astronaut;
typedef struct {
    Vec pos;
    Vec forward, right;
    float yaw_rate, pitch_rate, roll_rate, yaw_thrust;
    float pitch_lag, pitch_thrust, elevator;
    bool yaw_commanded, pitch_commanded;
    float speed, aileron;
    bool dead, dogfight;
    float crash_time;
    Vec crash_normal, crash_velocity;
    float speed_history[SPEED_SAMPLES], sample_clock;
    unsigned next_sample;
    Missile missiles[MISSILE_SLOTS];
    unsigned missiles_used;
    float fire_cooldown, reload_time;
    Enemy enemies[ENEMY_SLOTS];
    EnemyBlast enemy_blasts[ENEMY_SLOTS];
    unsigned next_enemy_blast;
    HostileShot hostile_shots[HOSTILE_SHOT_SLOTS];
    Vec frame_motion;
    float hit_flash;
    unsigned shutdowns;
    uint32_t encounter_seed;
    float encounter_timer;
    Astronaut astronauts[ASTRONAUT_SLOTS];
    unsigned rescued;
    float rescue_timer;
    float transit;
} Ship;

static Ship new_flight(bool dogfight, uint32_t seed)
{
    return (Ship){.dogfight = dogfight, .encounter_seed = seed,
                  .encounter_timer = dogfight ? 5.0f : 0};
}

static const Vec sun_direction = {-0.42f,0.66f,-0.62f};
static const float sun_radius = 0.17f;
static const Vec portal_home = {-410,-150,1070};
static const float portal_radius = 66;
static const float transit_duration = 1.65f;
static bool red_dimension;

enum { ROCKY, RINGED, ICE, EARTHLIKE, MOON_SYSTEM, METEORITES, DERELICT, EMPTY };
static const Planet templates[] = {
    {{0,0,0},1,"Rocky planet",{0x596378,0x697d91,0x889191,0x9b8585}},
    {{0,0,0},1,"Ringed planet",{0x825c43,0x996c49,0xaf8157,0xc49970}},
    {{0,0,0},1,"Ice world",{0x293d66,0x4c779b,0x77b5c5,0xc0e1e3}},
    {{0,0,0},1,"Earth-like planet",{0x235983,0x386f51,0x8b8055,0xc6d3d5}},
    {{0,0,0},1,"Moon system",{0x285995,0x4584c7,0x15376d,0x78aedb}},
    {{0,0,0},1,"Meteorite",{0x6a615b,0x85756b,0x544e50,0x9a8673}},
    {{0,0,0},1,"Derelict freighter",{0}},
};
enum {
    CHUNK_SIZE = 1800, CHUNK_RADIUS = 2,
    CHUNK_WIDTH = CHUNK_RADIUS*2+1, CHUNK_COUNT = CHUNK_WIDTH*CHUNK_WIDTH*CHUNK_WIDTH,
    BODIES_PER_CHUNK = 5, BODY_COUNT = CHUNK_COUNT*BODIES_PER_CHUNK
};
typedef struct { int64_t x, y, z; } ChunkCoord;
typedef struct { float distance, time, approaching; } PlanetAppearance;
typedef struct {
    ChunkCoord coord;
    Vec offset;
    int type, count;
    float radius, phase;
    uint32_t seed;
    bool valid;
    PlanetAppearance appearance[BODIES_PER_CHUNK];
} Chunk;
typedef struct {
    Planet planet;
    int type;
    float angle;
    uint32_t seed;
    PlanetAppearance *appearance;
} Body;
static Chunk chunks[CHUNK_COUNT];
static ChunkCoord origin;
static Body bodies[BODY_COUNT];
static size_t body_count;

static Star stars[STAR_COUNT];
enum { GALAXY_GRAINS = 1800, DEFAULT_GALAXIES = 3, RED_GALAXIES = 19 };
static SkyGrain galaxy_grains[RED_GALAXIES][GALAXY_GRAINS];
static Vec meteor_mesh[LAT + 1][LON];
enum { MAP_WIDTH = 1024, MAP_HEIGHT = 512, MAP_SIZE = MAP_WIDTH*MAP_HEIGHT };
static uint32_t surface_maps[METEORITES][MAP_SIZE];
static uint8_t cloud_map[MAP_SIZE];
static uint32_t pixels[MAX_PIXELS];
static float depth[MAX_PIXELS];
static uint32_t rng = 0x31415926;

static Vec add(Vec a, Vec b) { return (Vec){a.x+b.x, a.y+b.y, a.z+b.z}; }
static Vec sub(Vec a, Vec b) { return (Vec){a.x-b.x, a.y-b.y, a.z-b.z}; }
static Vec mul(Vec a, float b) { return (Vec){a.x*b, a.y*b, a.z*b}; }
static float dot(Vec a, Vec b) { return a.x*b.x + a.y*b.y + a.z*b.z; }
static Vec cross(Vec a, Vec b)
{
    return (Vec){a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x};
}
static float length(Vec a) { return sqrtf(dot(a, a)); }
static float clamp(float x, float lo, float hi) { return fminf(hi, fmaxf(lo, x)); }
static Vec unit(Vec a) { return mul(a, 1.0f / fmaxf(length(a), 0.00001f)); }
static float approach(float a, float b, float t) { return a + (b-a)*t; }

static uint64_t mix(uint64_t value)
{
    value = (value^(value >> 30))*UINT64_C(0xbf58476d1ce4e5b9);
    value = (value^(value >> 27))*UINT64_C(0x94d049bb133111eb);
    return value^(value >> 31);
}

static float fraction(uint64_t value)
{
    return (float)(mix(value) >> 40)/16777216.0f;
}

static bool same_chunk(ChunkCoord a, ChunkCoord b)
{
    return a.x == b.x && a.y == b.y && a.z == b.z;
}

static int chunk_slot(int64_t index)
{
    int slot = (int)(index%CHUNK_WIDTH);
    return slot < 0 ? slot+CHUNK_WIDTH : slot;
}

static uint64_t coordinate_key(ChunkCoord coord)
{
    return mix((uint64_t)coord.x+UINT64_C(0x819702)) ^
           mix((uint64_t)coord.y+UINT64_C(0x573abe)) ^
           mix((uint64_t)coord.z+UINT64_C(0xa63751));
}

static int64_t region_coordinate(int64_t chunk)
{
    return chunk/4-(chunk%4 < 0);
}

static Chunk generate_chunk(ChunkCoord coord)
{
    uint64_t key = coordinate_key(coord);
    if (red_dimension) key = mix(key^UINT64_C(0xb10dc17aa79bf022));
    uint64_t region = coordinate_key((ChunkCoord){region_coordinate(coord.x),
                        region_coordinate(coord.y),region_coordinate(coord.z)});
    Chunk chunk = {.coord = coord, .valid = true, .type = EMPTY, .seed = (uint32_t)key};
    unsigned density = red_dimension ? 58 : region%5 < 2 ? 18 : 42;
    if (key%100 < density) {
        static const int types[] = {ROCKY,ROCKY,ICE,EARTHLIKE,MOON_SYSTEM,
                                    RINGED,METEORITES,METEORITES,DERELICT};
        chunk.type = types[(key >> 12)%(sizeof types/sizeof types[0])];
        chunk.offset = (Vec){(fraction(key+1)-0.5f)*800,(fraction(key+2)-0.5f)*690,
                             (fraction(key+3)-0.5f)*800};
        chunk.radius = 75+155*fraction(key+4);
        if (chunk.type == RINGED) chunk.radius += 65;
        if (chunk.type == DERELICT) chunk.radius = 103+49*fraction(key+4);
        chunk.phase = 2*pi*fraction(key+5);
    }
    // Seed nearby landmarks so a fresh flight has several distinct places to explore.
    if (!red_dimension && coord.y == 0) {
        if (coord.x == 0 && coord.z == 0) {
            chunk.type = DERELICT;
            chunk.offset = (Vec){-270,-12,565};
            chunk.radius = 150;
            chunk.phase = 1.15f;
            chunk.seed -= chunk.seed%3;
        } else if (coord.x == -1 && coord.z == 0) {
            chunk.type = METEORITES;
            chunk.offset = (Vec){620,-105,550};
        } else if (coord.x == 0 && coord.z == 1) {
            chunk.type = EARTHLIKE;
            chunk.offset = (Vec){340,155,-410};
            chunk.radius = 227;
            chunk.phase = 0.28f;
        } else if (coord.x == -1 && coord.z == 1) {
            chunk.type = RINGED;
            chunk.offset = (Vec){645,360,195};
            chunk.radius = 300;
            chunk.phase = 0.28f;
        } else if (coord.x == 1 && coord.z == 1) {
            chunk.type = MOON_SYSTEM;
            chunk.offset = (Vec){-530,-380,475};
            chunk.radius = 186;
        } else if (coord.x == 0 && coord.z == 2) {
            chunk.type = ICE;
            chunk.offset = (Vec){-430,740,-280};
            chunk.radius = 246;
        }
    }
    if (red_dimension && coord.y == 0) {
        if (coord.x == 0 && coord.z == 0) {
            chunk.type = RINGED;
            chunk.offset = (Vec){285,-55,690};
            chunk.radius = 218;
            chunk.phase = 0.91f;
        } else if (coord.x == 0 && coord.z == 1) {
            chunk.type = ICE;
            chunk.offset = (Vec){255,445,-165};
            chunk.radius = 265;
            chunk.phase = 1.67f;
        } else if (coord.x == -1 && coord.z == 1) {
            chunk.type = MOON_SYSTEM;
            chunk.offset = (Vec){390,-395,340};
            chunk.radius = 263;
            chunk.phase = 0.45f;
        } else if (coord.x == 0 && coord.z == -1) {
            chunk.type = ROCKY;
            chunk.offset = (Vec){-260,280,560};
            chunk.radius = 250;
        }
    }
    chunk.count = chunk.type == METEORITES ? 5 : chunk.type == MOON_SYSTEM ?
                  3+(int)(key%3) : chunk.type == EMPTY ? 0 : 1;
    return chunk;
}

static void stream_chunks(void)
{
    // Every coordinate in the active cube owns a unique slot. Entering chunks
    // replace the departing ones, while overlapping chunks keep their data.
    for (int z = -CHUNK_RADIUS; z <= CHUNK_RADIUS; z++)
        for (int y = -CHUNK_RADIUS; y <= CHUNK_RADIUS; y++)
            for (int x = -CHUNK_RADIUS; x <= CHUNK_RADIUS; x++) {
                ChunkCoord coord = {origin.x+x,origin.y+y,origin.z+z};
                int slot = (chunk_slot(coord.z)*CHUNK_WIDTH+chunk_slot(coord.y))*CHUNK_WIDTH
                           +chunk_slot(coord.x);
                if (!chunks[slot].valid || !same_chunk(chunks[slot].coord,coord))
                    chunks[slot] = generate_chunk(coord);
            }
}

static void rebase(Vec *position)
{
    int x = (int)floorf((position->x+CHUNK_SIZE*0.5f)/CHUNK_SIZE);
    int y = (int)floorf((position->y+CHUNK_SIZE*0.5f)/CHUNK_SIZE);
    int z = (int)floorf((position->z+CHUNK_SIZE*0.5f)/CHUNK_SIZE);
    if (x == 0 && y == 0 && z == 0) return;
    origin.x += x;
    origin.y += y;
    origin.z += z;
    *position = sub(*position,(Vec){x*CHUNK_SIZE,y*CHUNK_SIZE,z*CHUNK_SIZE});
    stream_chunks();
}

static bool portal_position(Vec *center)
{
    if (origin.x < -3 || origin.x > 3 || origin.y < -3 || origin.y > 3 ||
        origin.z < -3 || origin.z > 3) return false;
    *center = sub(portal_home,(Vec){origin.x*CHUNK_SIZE,origin.y*CHUNK_SIZE,
                                  origin.z*CHUNK_SIZE});
    return true;
}

static void set_dimension(bool next)
{
    if (next == red_dimension) return;
    red_dimension = next;
    memset(chunks,0,sizeof chunks);
}

static void add_body(int type, Vec position, float radius, float angle, uint32_t seed,
                     PlanetAppearance *appearance)
{
    static const uint32_t rocky_palettes[][4] = {
        {0x596378,0x697d91,0x889191,0x9b8585},
        {0x684d54,0x865b5b,0x9e766c,0xa98980},
        {0x545e5d,0x687a72,0x849080,0x9fa292},
    };
    Body body = {templates[type],type,angle,seed,appearance};
    body.planet.center = position;
    body.planet.radius = radius;
    if (type == ROCKY) memcpy(body.planet.colors,rocky_palettes[seed%3],
                             sizeof body.planet.colors);
    if (type == DERELICT && seed%3 == 1) body.planet.name = "Derelict tanker";
    if (type == DERELICT && seed%3 == 2) body.planet.name = "Stripped freighter";
    bodies[body_count++] = body;
}

static void update_bodies(float time)
{
    body_count = 0;
    for (int i = 0; i < CHUNK_COUNT; i++) {
        Chunk *chunk = &chunks[i];
        if (!chunk->count) continue;
        Vec center = add(chunk->offset,(Vec){(float)(chunk->coord.x-origin.x)*CHUNK_SIZE,
                         (float)(chunk->coord.y-origin.y)*CHUNK_SIZE,
                         (float)(chunk->coord.z-origin.z)*CHUNK_SIZE});
        float phase = chunk->phase;
        if (chunk->type == METEORITES) {
            for (int j = 0; j < chunk->count; j++) {
                uint64_t seed = (uint64_t)chunk->seed+j*13u;
                float angle = phase+0.12f*time+j*1.35f;
                Vec offset = {cosf(angle)*(35+j*19),
                              (fraction(seed+1)-0.5f)*135,
                              sinf(angle)*(40+j*28)};
                add_body(METEORITES,add(center,offset),9+23*fraction(seed),angle,(uint32_t)seed,NULL);
            }
        } else if (chunk->type == DERELICT) {
            float angle = phase+time*0.031f;
            float drift_angle = phase+time*0.047f;
            Vec drift = {sinf(drift_angle)*105,sinf(drift_angle*2)*22,cosf(drift_angle)*64};
            add_body(DERELICT,add(center,drift),chunk->radius,angle,chunk->seed,NULL);
        } else {
            add_body(chunk->type,center,chunk->radius,phase,chunk->seed,&chunk->appearance[0]);
            if (chunk->type != MOON_SYSTEM) continue;
            for (int j = 1; j < chunk->count; j++) {
                float angle = phase+j*1.83f+time*(0.39f-0.058f*j);
                float orbit = chunk->radius*(1.12f+0.44f*j);
                Vec offset = {orbit*cosf(angle),orbit*sinf(angle)*(0.13f*j-0.32f),
                              orbit*sinf(angle)};
                add_body(ROCKY,add(center,offset),11+6*j,angle,chunk->seed+j,&chunk->appearance[j]);
            }
        }
    }
}

enum { AUDIO_RATE = 48000, AUDIO_BLOCK = 512 };
enum {
    RADIO_RATE = 12000, RADIO_LINES = 10, RADIO_SLOT = RADIO_RATE*6,
    RADIO_STEP = AUDIO_RATE/RADIO_RATE, RADIO_OPEN = AUDIO_RATE*13/100,
    RADIO_CLOSE = AUDIO_RATE*19/100
};
typedef struct {
    Uint8 *voice;
    unsigned lengths[RADIO_LINES];
    bool enabled;
    uint64_t next;
    uint32_t random;
    int clip, last_spoken;
    float previous_noise, gain;
} Radio;

typedef struct {
    SDL_AudioDeviceID device;
    uint64_t samples;
    float engine_phase, engine_level;
    int impact, restart, missile_launch, missile_hit, rescue, turbulence;
    float turbulence_noise;
    uint32_t noise;
    Radio radio;
} Audio;

static bool load_radio(Radio *radio)
{
    char *directory = SDL_GetBasePath();
    if (!directory) return false;
    const char filename[] = "radio.wav";
    size_t size = strlen(directory)+sizeof filename;
    char *path = SDL_malloc(size);
    if (!path) {
        SDL_free(directory);
        return false;
    }
    SDL_snprintf(path,size,"%s%s",directory,filename);
    SDL_AudioSpec format;
    Uint32 length = 0;
    bool loaded = SDL_LoadWAV(path,&format,&radio->voice,&length) != NULL;
    SDL_free(path);
    SDL_free(directory);
    if (!loaded) return false;
    if (format.freq != RADIO_RATE || format.format != AUDIO_U8 ||
        format.channels != 1 || length != RADIO_SLOT*RADIO_LINES) {
        SDL_FreeWAV(radio->voice);
        radio->voice = NULL;
        return false;
    }
    for (int i = 0; i < RADIO_LINES; i++) {
        unsigned end = RADIO_SLOT;
        const Uint8 *voice = radio->voice+i*RADIO_SLOT;
        while (end && voice[end-1] == 128) end--;
        radio->lengths[i] = end;
    }
    radio->enabled = false;
    radio->last_spoken = -1;
    radio->random = (uint32_t)SDL_GetPerformanceCounter();
    return true;
}

static uint32_t radio_random(Radio *radio)
{
    radio->random = radio->random*1664525u+1013904223u;
    return radio->random >> 8;
}

static float radio_sample(Radio *radio, uint64_t sample, float noise)
{
    if (!radio->enabled || sample < radio->next) return 0;
    unsigned age = (unsigned)(sample-radio->next);
    if (age == 0) {
        uint32_t choice = radio_random(radio);
        radio->clip = (int)(choice%RADIO_LINES);
        if (radio->last_spoken >= 0 && (choice >> 8)%7 == 0) {
            radio->clip = RADIO_LINES;
        } else {
            if (radio->clip == radio->last_spoken) radio->clip = (radio->clip+1)%RADIO_LINES;
            radio->last_spoken = radio->clip;
        }
        radio->gain = 0.19f+0.07f*(radio_random(radio)%256)/255;
        radio->previous_noise = 0;
    }
    bool speaking = radio->clip < RADIO_LINES;
    unsigned voice_length = speaking ? radio->lengths[radio->clip]*RADIO_STEP : 0;
    unsigned close = RADIO_OPEN+voice_length;
    if (age >= close+RADIO_CLOSE) {
        radio->next = sample+AUDIO_RATE*(9+radio_random(radio)%16u);
        return 0;
    }

    float hiss = noise-radio->previous_noise*0.68f;
    radio->previous_noise = noise;
    if (age < RADIO_OPEN || age >= close) {
        bool opening = age < RADIO_OPEN;
        unsigned edge_age = opening ? age : age-close;
        float progress = (float)edge_age/(opening ? RADIO_OPEN : RADIO_CLOSE);
        float burst = (1-progress)*(1-progress);
        float click = progress < 0.09f ?
            0.05f*(1-progress/0.09f)*sinf(2*pi*1020*edge_age/AUDIO_RATE) : 0;
        return hiss*(0.012f+0.086f*burst)+click;
    }

    unsigned elapsed = age-RADIO_OPEN;
    unsigned frame = elapsed/RADIO_STEP;
    const Uint8 *voice = radio->voice+radio->clip*RADIO_SLOT;
    float a = voice[frame]-128;
    float b = frame+1 < radio->lengths[radio->clip] ? voice[frame+1]-128 : 0;
    float speech = approach(a,b,(float)(elapsed%RADIO_STEP)/RADIO_STEP)/128.0f;
    return radio->gain*speech/(1+0.30f*fabsf(speech))+0.012f*hiss;
}

static void synthesize(Audio *audio, float out[AUDIO_BLOCK], float thrust)
{
    const float effects_gain = 0.45f;
    const float master_gain = 0.60f;
    const float radio_gain = 0.60f;
    for (int i = 0; i < AUDIO_BLOCK; i++, audio->samples++) {
        float t = (float)(audio->samples % (AUDIO_RATE*96u))/AUDIO_RATE;
        audio->noise = audio->noise*1664525u+1013904223u;
        float noise = (float)(audio->noise >> 16)/32768.0f-1;
        float ambient = (0.014f+0.006f*sinf(2*pi*t/12))*sinf(2*pi*43*t)
                        + 0.008f*sinf(2*pi*67*t);
        audio->engine_level = approach(audio->engine_level,thrust,0.0012f);
        audio->engine_phase += 2*pi*(45+55*audio->engine_level)/AUDIO_RATE;
        if (audio->engine_phase >= 2*pi) audio->engine_phase -= 2*pi;
        float effects = audio->engine_level*(0.046f*sinf(audio->engine_phase) +
                        0.017f*sinf(audio->engine_phase*3) + 0.010f*noise);

        if (audio->impact > 0) {
            float left = (float)audio->impact--/(AUDIO_RATE/2);
            effects += left*left*(0.33f*noise+0.21f*sinf(2*pi*(50*left+20)*left));
        }
        if (audio->turbulence > 0) {
            float left = (float)audio->turbulence--/(AUDIO_RATE/2);
            audio->turbulence_noise = approach(audio->turbulence_noise,noise,0.12f);
            float rattle = 0.48f+0.52f*fabsf(sinf(2*pi*19*t));
            effects += left*left*rattle*(0.39f*audio->turbulence_noise+0.13f*sinf(2*pi*62*t));
        }
        if (audio->restart > 0) {
            float left = (float)audio->restart--/(AUDIO_RATE/5);
            effects += 0.12f*left*sinf(2*pi*(140-65*left)*left);
        }
        if (audio->missile_launch > 0) {
            float left = (float)audio->missile_launch--/(AUDIO_RATE/7);
            effects += 0.23f*left*left*(noise*0.52f+sinf(pi*(7+14*left)*left)*0.48f);
        }
        if (audio->rescue > 0) {
            float age = 1-(float)audio->rescue--/(AUDIO_RATE/4);
            float note = age < 0.46f ? 3.2f*age : 3.2f*0.46f+4.3f*(age-0.46f);
            effects += 0.11f*sinf(2*pi*note*36)*clamp(age*24,0,1)*(1-age);
        }
        if (audio->missile_hit > 0) {
            float left = (float)audio->missile_hit--/(AUDIO_RATE/4);
            effects += 0.18f*left*left*(noise*0.75f+sinf(2*pi*22*left)*0.25f);
        }
        float radio = radio_sample(&audio->radio,audio->samples,noise);
        out[i] = clamp(master_gain*(ambient+effects_gain*effects+radio_gain*radio),-1,1);
    }
}

static void queue_audio(Audio *audio, float thrust)
{
    if (!audio->device) return;
    float block[AUDIO_BLOCK];
    while (SDL_GetQueuedAudioSize(audio->device) < 3*sizeof block) {
        synthesize(audio,block,thrust);
        if (SDL_QueueAudio(audio->device,block,sizeof block) < 0) break;
    }
}

static float random01(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return (float)(rng >> 8) / 16777216.0f;
}

static float terrain_roughness(int planet)
{
    return planet == METEORITES ? 0.22f :
           planet == RINGED || planet == EARTHLIKE ? 0.014f : 0.055f;
}

static unsigned earth_surface(float latitude, float longitude)
{
    // Broad continent silhouettes, sampled once per facet.
    static const float continents[][4] = {
        {-105, 47, 42, 24}, {-86, 24, 22, 14}, {-62, -14, 20, 33},
        {-41, 71, 16, 11}, {13, 49, 27, 15}, {21, 7, 26, 34},
        {86, 50, 63, 24}, {80, 23, 29, 15}, {123, 5, 26, 10},
        {136, -25, 24, 14},
    };
    if (latitude < -68 || latitude > 77) return 3;
    float coast = 0.18f*sinf(longitude*0.23f + latitude*0.12f) +
                  0.10f*cosf(latitude*0.47f - longitude*0.16f);
    for (size_t i = 0; i < sizeof continents / sizeof continents[0]; i++) {
        const float *shape = continents[i];
        float x = remainderf(longitude-shape[0],360)/shape[2];
        float y = (latitude-shape[1])/shape[3];
        if (x*x+y*y < 1+coast)
            return (longitude > -17 && longitude < 55 && latitude > 15 && latitude < 32)
                   ? 2 : 1;
    }
    return 0;
}

static unsigned moon_surface(float latitude, float longitude)
{
    static const float basins[][3] = {
        {-25, 27, 24}, {29, 41, 15}, {53, 12, 12},
        {-16, -24, 11}, {10, -45, 9}, {140, 21, 19}, {-132, -34, 15},
    };
    for (size_t i = 0; i < sizeof basins / sizeof basins[0]; i++) {
        const float *basin = basins[i];
        float x = remainderf(longitude-basin[0],360)*cosf(latitude*pi/180);
        float y = latitude-basin[1];
        float distance = sqrtf(x*x+y*y);
        if (distance < basin[2]*0.79f) return 2;
        if (distance < basin[2]) return 3;
    }
    return cosf(latitude*0.66f + longitude*0.75f) > 0.65f ? 1 : 0;
}

static uint32_t shade(uint32_t color, float light)
{
    unsigned r = (unsigned)clamp(((color >> 16) & 255)*light, 0, 255);
    unsigned g = (unsigned)clamp(((color >> 8) & 255)*light, 0, 255);
    unsigned b = (unsigned)clamp((color & 255)*light, 0, 255);
    return 0xff000000u | (r << 16) | (g << 8) | b;
}

static float terrain_gradient(int x, int y, int z)
{
    uint32_t key = (uint32_t)x*0x8da6b343u ^ (uint32_t)y*0xd8163841u ^ (uint32_t)z*0xcb1ab31fu;
    key ^= key >> 15;
    key *= 0x85ebca6bu;
    key ^= key >> 13;
    return (float)(key >> 16)/65535.0f;
}

static float smoothstep(float x)
{
    x = clamp(x,0,1);
    return x*x*(3-2*x);
}

static float terrain_noise(Vec p, float frequency)
{
    p = mul(p,frequency);
    int x = (int)floorf(p.x), y = (int)floorf(p.y), z = (int)floorf(p.z);
    float u = smoothstep(p.x-x), v = smoothstep(p.y-y), w = smoothstep(p.z-z);
    float a = approach(terrain_gradient(x,y,z),terrain_gradient(x+1,y,z),u);
    float b = approach(terrain_gradient(x,y+1,z),terrain_gradient(x+1,y+1,z),u);
    float c = approach(terrain_gradient(x,y,z+1),terrain_gradient(x+1,y,z+1),u);
    float d = approach(terrain_gradient(x,y+1,z+1),terrain_gradient(x+1,y+1,z+1),u);
    return approach(approach(a,b,v),approach(c,d,v),w);
}

static uint32_t mix_color(uint32_t a, uint32_t b, float weight)
{
    unsigned r = (unsigned)approach((a>>16)&255,(b>>16)&255,weight);
    unsigned g = (unsigned)approach((a>>8)&255,(b>>8)&255,weight);
    unsigned k = (unsigned)approach(a&255,b&255,weight);
    return 0xff000000u | (r<<16) | (g<<8) | k;
}

static void build_surface_maps(void)
{
    for (int y = 0; y < MAP_HEIGHT; y++) {
        float phi = pi*(y+0.5f)/MAP_HEIGHT;
        float latitude = 90-180*(y+0.5f)/MAP_HEIGHT;
        for (int x = 0; x < MAP_WIDTH; x++) {
            float theta = 2*pi*(x+0.5f)/MAP_WIDTH;
            float longitude = 360*(x+0.5f)/MAP_WIDTH-270;
            Vec p = {sinf(phi)*cosf(theta),cosf(phi),sinf(phi)*sinf(theta)};
            float large = terrain_noise(p,5);
            float medium = terrain_noise(add(p,(Vec){0.41f,-0.2f,0.3f}),17);
            float fine = terrain_noise(p,48);
            float grain = terrain_noise(p,168);
            float terrain = 0.57f*large+0.28f*medium+0.15f*fine;
            float relief = 0.72f+0.26f*medium+0.22f*fine+0.10f*grain;
            int k = y*MAP_WIDTH+x;

            unsigned earth = earth_surface(latitude+8*(medium-0.5f),
                                           longitude+13*(medium-0.5f)+4*(fine-0.5f));
            uint32_t land;
            if (earth == 0) land = mix_color(0x102e5c,0x2976a6,smoothstep(terrain*1.65f-0.38f));
            else if (earth == 3) land = mix_color(0x9fc1ce,0xe3e9e5,terrain);
            else {
                float dry = earth == 2 ? 0.55f+terrain*0.36f :
                    smoothstep((terrain-0.40f)*3.2f)*(1-fabsf(p.y)*0.45f);
                land = mix_color(mix_color(0x28463d,0x678254,medium),0xad9265,dry);
            }
            surface_maps[EARTHLIKE][k] = shade(land,earth == 0 ? 0.96f+0.07f*grain : relief);
            if (earth == 0) surface_maps[EARTHLIKE][k] &= 0x00ffffffu;

            float jet = sinf(p.y*49+2.6f*large+1.6f*medium)*0.13f;
            float belts = clamp(0.52f+0.32f*sinf(p.y*17+large*0.8f)+jet,0,1);
            surface_maps[RINGED][k] = shade(mix_color(0x91634f,0xdac6a0,belts),0.88f+0.26f*medium);

            float veins = fabsf(sinf(18*p.x-22*p.z+8*p.y+7*large+2.3f*medium));
            uint32_t ice = mix_color(0x2d587d,0xaed0d5,
                                     smoothstep(0.1f+fabsf(p.y)*0.65f+veins*0.25f));
            surface_maps[ICE][k] = shade(ice,relief);
            unsigned basin = moon_surface(latitude+6*(medium-0.5f),
                                           longitude+9*(medium-0.5f));
            uint32_t basin_color = mix_color(templates[MOON_SYSTEM].colors[basin],
                                             0x7d8b98,basin == 3 ? 0.62f : 0.44f);
            surface_maps[MOON_SYSTEM][k] = shade(basin_color,relief);
            surface_maps[ROCKY][k] = shade(mix_color(0x514b50,0x9a8b7a,
                                            smoothstep(terrain*1.42f-0.19f)),relief);

            Vec wind = {p.x+0.34f*p.y,p.y*1.65f,p.z-0.22f*p.y};
            float cloud = 0.60f*terrain_noise(wind,6)+0.25f*terrain_noise(wind,15)+
                          0.15f*terrain_noise(wind,36);
            cloud += 0.14f*sinf(p.y*26+large*6+2.6f*p.z);
            cloud_map[k] = (uint8_t)(235*smoothstep((cloud-0.44f)*3.8f));
        }
    }
}

static void init_space(void)
{
    build_surface_maps();
    uint32_t star_seed = rng;
    const Vec galaxy_centers[] = {
        {-0.64f,0.25f,1}, {0.72f,0.48f,1}, {0.15f,-0.36f,-1},
        {-0.46f,0.50f,1}, {-0.91f,-0.31f,1}, {-0.14f,0.04f,1}, {0.41f,-0.24f,1},
        {0.92f,0.13f,1}, {-1,-0.23f,0.24f}, {-1,0.44f,-0.44f}, {1,-0.26f,0.06f},
        {1,0.12f,-0.72f}, {-0.68f,-0.25f,-1}, {0.52f,0.36f,-1}, {0.80f,-0.38f,-1},
        {0.19f,1,0.29f}, {-0.64f,0.73f,0.18f}, {-0.31f,-1,-0.15f}, {0.48f,-0.85f,0.24f}
    };
    const float galaxy_tilts[] = {0.48f,-0.72f,0.92f};
    for (int k = 0; k < RED_GALAXIES; k++) {
        Vec center = unit(galaxy_centers[k]);
        Vec east = unit(cross((Vec){0,1,0},center));
        Vec north = cross(center,east);
        float tilt = k < DEFAULT_GALAXIES ? galaxy_tilts[k] : 2*pi*random01();
        float cs = cosf(tilt), sn = sinf(tilt);
        for (int i = 0; i < GALAXY_GRAINS; i++) {
            float spread = k < DEFAULT_GALAXIES ? 0.38f : 0.22f+(k%4)*0.043f;
            float radius = spread*powf(random01(),1.5f);
            float angle = random01()*2*pi;
            if (i % 5 != 0)
                angle = (i%2)*pi + radius*8.5f + (random01()-0.5f)*0.95f;
            float x = radius*cosf(angle), y = 0.44f*radius*sinf(angle);
            Vec offset = add(mul(east,x*cs-y*sn),mul(north,x*sn+y*cs));
            unsigned glow = 3 + (unsigned)(10.0f*random01()*(1-radius/0.41f));
            galaxy_grains[k][i] = (SkyGrain){unit(add(center,offset)),
                glow+(k==1 ? 4 : 0), glow, glow+(k!=1 ? 5 : 0)};
        }
    }
    rng = star_seed;
    for (int i = 0; i < STAR_COUNT; i++) {
        float span = i < 360 ? 650.0f : i < 900 ? 2200.0f : 7400.0f;
        unsigned level = 100 + (unsigned)(random01()*133);
        stars[i] = (Star){{random01()*span, random01()*span, random01()*span},
                          span, 0xff000000u | level*0x010101u};
    }
    for (int i = 0; i <= LAT; i++) {
        float phi = pi*i/LAT;
        for (int j = 0; j < LON; j++) {
            float theta = 2*pi*j/LON;
            float radius = 1.0f+terrain_roughness(METEORITES)*sinf(phi)*
                           sinf(theta*5+phi*9)*cosf(theta*3-phi*5);
            meteor_mesh[i][j] = mul((Vec){sinf(phi)*cosf(theta),cosf(phi),
                                        sinf(phi)*sinf(theta)},radius);
        }
    }
}

static Camera orientation(const Ship *ship)
{
    if (dot(ship->forward,ship->forward) == 0)
        return (Camera){ship->pos,{1,0,0},{0,1,0},{0,0,1}};
    return (Camera){ship->pos,ship->right,cross(ship->forward,ship->right),ship->forward};
}

static void rotate_axes(Vec *first, Vec *second, float angle)
{
    float cosine = cosf(angle), sine = sinf(angle);
    Vec original = *first;
    *first = add(mul(original,cosine),mul(*second,sine));
    *second = sub(mul(*second,cosine),mul(original,sine));
}

static void turn_ship(Ship *ship, float yaw, float pitch, float roll)
{
    Camera pose = orientation(ship);
    rotate_axes(&pose.forward,&pose.right,yaw);
    rotate_axes(&pose.forward,&pose.up,pitch);
    rotate_axes(&pose.right,&pose.up,roll);
    ship->forward = unit(pose.forward);
    ship->right = unit(cross(pose.up,ship->forward));
}

static Vec camera_point(Camera c, Vec p)
{
    Vec delta = sub(p, c.eye);
    return (Vec){dot(delta, c.right), dot(delta, c.up), dot(delta, c.forward)};
}

static Screen project(Vec p)
{
    float inv = 1.0f / p.z;
    return (Screen){WIDTH*0.5f + focal*p.x*inv, HEIGHT*0.5f - focal*p.y*inv, inv};
}

static float edge(Screen a, Screen b, float x, float y)
{
    return (b.x-a.x)*(y-a.y) - (b.y-a.y)*(x-a.x);
}

static void raster(Screen a, Screen b, Screen c, uint32_t color, const float *light)
{
    float area = edge(a, b, c.x, c.y);
    if (fabsf(area) < 0.001f) return;
    float la = light ? light[0] : 0;
    float lb = light ? light[1] : 0;
    float lc = light ? light[2] : 0;
    if (area < 0) {
        Screen swap = b;
        b = c;
        c = swap;
        float level = lb;
        lb = lc;
        lc = level;
        area = -area;
    }
    float inv_area = 1/area;
    la *= a.inv_z;
    lb *= b.inv_z;
    lc *= c.inv_z;
    int left = (int)fmaxf(0, floorf(fminf(a.x, fminf(b.x, c.x))));
    int right = (int)fminf(WIDTH-1, ceilf(fmaxf(a.x, fmaxf(b.x, c.x))));
    int top = (int)fmaxf(0, floorf(fminf(a.y, fminf(b.y, c.y))));
    int bottom = (int)fminf(HEIGHT-1, ceilf(fmaxf(a.y, fmaxf(b.y, c.y))));
    for (int y = top; y <= bottom; y++) {
        float wa = edge(b, c, left+0.5f, y+0.5f);
        float wb = edge(c, a, left+0.5f, y+0.5f);
        float wc = edge(a, b, left+0.5f, y+0.5f);
        for (int x = left; x <= right; x++) {
            if (wa >= 0 && wb >= 0 && wc >= 0) {
                float z = (wa*a.inv_z + wb*b.inv_z + wc*c.inv_z)*inv_area;
                int index = y*WIDTH + x;
                if (z > depth[index]) {
                    depth[index] = z;
                    pixels[index] = light ?
                        shade(color,(wa*la+wb*lb+wc*lc)*inv_area/z) : color;
                }
            }
            wa -= c.y-b.y;
            wb -= a.y-c.y;
            wc -= b.y-a.y;
        }
    }
}

static void triangle_shaded(Camera cam, Vec a, Vec b, Vec c, uint32_t color, const float *light)
{
    Vec in[3] = {camera_point(cam, a), camera_point(cam, b), camera_point(cam, c)};
    Vec clipped[4];
    float clipped_light[4];
    int count = 0;
    for (int i = 0; i < 3; i++) {
        int next = (i+1)%3;
        Vec p = in[i], q = in[next];
        bool p_inside = p.z >= near_plane, q_inside = q.z >= near_plane;
        if (p_inside) {
            clipped[count] = p;
            if (light) clipped_light[count] = light[i];
            count++;
        }
        if (p_inside != q_inside) {
            float t = (near_plane-p.z)/(q.z-p.z);
            clipped[count] = add(p,mul(sub(q,p),t));
            if (light) clipped_light[count] = approach(light[i],light[next],t);
            count++;
        }
    }
    for (int i = 1; i + 1 < count; i++) {
        float face_light[3];
        if (light) {
            face_light[0] = clipped_light[0];
            face_light[1] = clipped_light[i];
            face_light[2] = clipped_light[i+1];
        }
        raster(project(clipped[0]),project(clipped[i]),project(clipped[i+1]),
               color,light ? face_light : NULL);
    }
}

static void triangle(Camera cam, Vec a, Vec b, Vec c, uint32_t color)
{
    triangle_shaded(cam,a,b,c,color,NULL);
}

static float wrap(float x, float span) { return x - span*floorf(x/span+0.5f); }

static void sky_pixel(Camera cam, Vec direction, unsigned r, unsigned g, unsigned b,
                      unsigned limit)
{
    Vec view = {dot(direction,cam.right),dot(direction,cam.up),dot(direction,cam.forward)};
    if (view.z <= 0.1f) return;
    Screen p = project(view);
    if (p.x < 0 || p.x >= WIDTH || p.y < 0 || p.y >= HEIGHT) return;
    uint32_t *pixel = &pixels[(int)p.y*WIDTH+(int)p.x];
    unsigned red = (unsigned)fminf(limit,((*pixel >> 16)&255)+r);
    unsigned green = (unsigned)fminf(limit,((*pixel >> 8)&255)+g);
    unsigned blue = (unsigned)fminf(limit,(*pixel&255)+b);
    *pixel = 0xff000000u | (red<<16) | (green<<8) | blue;
}

static void draw_deep_sky(Camera cam, float time)
{
    int galaxies = red_dimension ? RED_GALAXIES : DEFAULT_GALAXIES;
    for (int k = 0; k < galaxies; k++)
        for (int i = 0; i < GALAXY_GRAINS; i++) {
            SkyGrain grain = galaxy_grains[k][i];
            if (red_dimension)
                sky_pixel(cam,grain.direction,grain.r*2,grain.g/(k%2+1),grain.b*(k%3+1),184);
            else sky_pixel(cam,grain.direction,grain.r,grain.g,grain.b,81);
        }

    const float starts[] = {5.0f, 19.0f, 39.0f, 54.0f};
    const Vec origins[] = {{-0.24f,0.43f,1}, {0.99f,0.24f,0.44f},
                           {0.32f,0.38f,-1}, {-0.77f,0.22f,1}};
    const Vec travel[] = {{0.58f,-0.22f,0}, {-0.23f,-0.25f,0.51f},
                          {-0.57f,-0.18f,0}, {0.44f,-0.32f,0}};
    float cycle = floorf(time/72.0f);
    float clock = time-cycle*72.0f;
    for (int i = 0; i < 4; i++) {
        float age = clock-starts[i]-1.5f*sinf(cycle*2.7f);
        if (age <= 0 || age > 1.45f) continue;
        float envelope = clamp(age/0.14f,0,1)*clamp((1.45f-age)/0.33f,0,1);
        Vec origin = add(origins[i],(Vec){0,0.12f*sinf(cycle*1.7f),0});
        for (int j = 38; j >= 0; j--) {
            float tail = j/38.0f;
            float t = age-tail*0.38f;
            if (t <= 0) continue;
            float light = envelope*(1-tail)*(1-tail);
            Vec point = add(origin,mul(travel[i],t));
            sky_pixel(cam,point,(unsigned)(48*light),(unsigned)(129*light),
                      (unsigned)(235*light),255);
            if (j < 11) {
                point = add(point,mul(cam.up,0.0045f));
                sky_pixel(cam,point,(unsigned)(20*light),(unsigned)(70*light),
                          (unsigned)(158*light),255);
            }
        }
    }
}

static float star_glitter(int index, float time)
{
    if (index < 900 || index%17 != 0) return 0;
    float period = 8.0f + (index%13)*0.43f;
    float age = fmodf(time+(index%113)*0.137f,period);
    if (age >= 0.72f) return 0;
    float pulse = sinf(pi*age/0.72f);
    return pulse*pulse;
}

static void draw_stars(Camera cam, float time)
{
    float sun_edge = length(sun_direction)/sqrtf(1+sun_radius*sun_radius);
    Vec phase = {0,0,0};
    for (int i = 0; i < STAR_COUNT; i++) {
        float span = stars[i].span;
        if (i == 0 || stars[i-1].span != span) {
            int64_t period = (int64_t)span;
            phase = (Vec){(float)((origin.x%period)*CHUNK_SIZE%period),
                          (float)((origin.y%period)*CHUNK_SIZE%period),
                          (float)((origin.z%period)*CHUNK_SIZE%period)};
        }
        Vec p = sub(stars[i].offset,add(cam.eye,phase));
        p = (Vec){wrap(p.x, span), wrap(p.y, span), wrap(p.z, span)};
        float distance = length(p);
        if (distance >= span*0.5f) continue;
        Vec view = {dot(p, cam.right), dot(p, cam.up), dot(p, cam.forward)};
        if (view.z < 12) continue;
        if (dot(p,sun_direction) > distance*sun_edge) continue;
        Screen pt = project(view);
        if (pt.x < 0 || pt.x >= WIDTH || pt.y < 0 || pt.y >= HEIGHT) continue;
        int idx = (int)pt.y*WIDTH+(int)pt.x;
        if (pt.inv_z > depth[idx]) {
            depth[idx] = pt.inv_z;
            float fade = clamp((span*0.5f-distance)/(span*0.05f), 0, 1);
            fade *= clamp((view.z-12)/32,0,1);
            float level = stars[i].color & 255;
            level = approach(level,255,star_glitter(i,time));
            pixels[idx] = shade(0xffffffu,
                (8.0f + (level-8.0f)*fade)/255.0f);
        }
    }
}

static float solar_spot(Vec surface, float x, float y, float width, float height)
{
    float u = (surface.x-x)/width;
    float v = (surface.y-y)/height;
    return 0.63f*smoothstep((1-u*u-v*v)*2.1f);
}

static uint32_t photosphere(float u, float v, float radial_squared, float time)
{
    float limb = sqrtf(1-radial_squared);
    Vec surface = {u,v,limb};
    Vec plasma = add(surface,(Vec){time*0.015f,0,time*0.012f});
    float granules = terrain_noise(plasma,25);
    float threads = terrain_noise(plasma,44);
    float flow = terrain_noise(plasma,5.5f);
    float brightness = 0.58f+0.38f*limb+0.17f*(granules-0.5f)+
                       0.07f*(threads-0.5f)+0.09f*(flow-0.5f);

    float drift = 0.065f*sinf(time*0.028f);
    float spots = solar_spot(surface,-0.46f+drift,0.27f,0.062f,0.047f)+
                  solar_spot(surface,-0.36f+drift,0.22f,0.033f,0.027f)+
                  solar_spot(surface,0.38f+drift,-0.26f,0.097f,0.054f);
    brightness -= spots*(0.66f+0.26f*granules);
    uint32_t color = mix_color(0xb22f09,0xffdb94,smoothstep(brightness));
    return mix_color(color,0xfff2d5,smoothstep((brightness-0.63f)*2.65f)*0.84f);
}

static void draw_sun(Camera cam, float time)
{
    const float corona = 1.68f;
    const float extent = sun_radius*corona;
    Vec center = unit(sun_direction);
    Vec view = {dot(center,cam.right),dot(center,cam.up),dot(center,cam.forward)};
    if (view.z < 0.34f) return;
    Vec east = unit(cross((Vec){0,1,0},center));
    Vec north = cross(center,east);

    Screen screen = project(view);
    float bound = focal*extent/(view.z-extent);
    float sx = bound*(1+fabsf(view.x/view.z));
    float sy = bound*(1+fabsf(view.y/view.z));
    if (screen.x+sx < 0 || screen.x-sx >= WIDTH ||
        screen.y+sy < 0 || screen.y-sy >= HEIGHT) return;
    int left = (int)clamp(floorf(screen.x-sx),0,WIDTH-1);
    int right = (int)clamp(ceilf(screen.x+sx),0,WIDTH-1);
    int top = (int)clamp(floorf(screen.y-sy),0,HEIGHT-1);
    int bottom = (int)clamp(ceilf(screen.y+sy),0,HEIGHT-1);
    for (int y = top; y <= bottom; y++) {
        Vec row = add(cam.forward,mul(cam.up,(HEIGHT*0.5f-y-0.5f)/focal));
        for (int x = left; x <= right; x++) {
            Vec ray = add(row,mul(cam.right,(x+0.5f-WIDTH*0.5f)/focal));
            float plane = dot(ray,center);
            if (plane <= 0) continue;
            float scale = 1/(plane*sun_radius);
            float u = dot(ray,east)*scale;
            float v = dot(ray,north)*scale;
            float radius_squared = u*u+v*v;
            if (radius_squared >= corona*corona) continue;
            int index = y*WIDTH+x;
            if (radius_squared <= 1) {
                pixels[index] = photosphere(u,v,radius_squared,time);
                depth[index] = plane/60000;
            } else {
                float radius = sqrtf(radius_squared);
                float edge = radius-1;
                float plume = terrain_noise((Vec){u/radius,v/radius,time*0.009f},8);
                float falloff = expf(-edge*(11.2f-4.1f*plume));
                float glow = falloff*smoothstep((corona-radius)*3.2f)*(0.20f+0.35f*plume);
                uint32_t tint = mix_color(0xc84712,0xffaf54,falloff);
                pixels[index] = mix_color(pixels[index],tint,glow);
            }
        }
    }
}

static void planet_face(Camera cam, const Planet *p, Vec a, Vec b, Vec c, uint32_t color)
{
    Vec normal = cross(sub(b, a), sub(c, a));
    Vec center = mul(add(add(a, b), c), 1.0f/3);
    if (dot(normal, center) < 0) normal = mul(normal, -1);
    if (dot(normal, sub(sub(cam.eye, p->center), center)) <= 0) return;
    float brightness = 0.21f + 0.85f*fmaxf(0, dot(unit(normal),sun_direction));
    triangle(cam, add(a,p->center), add(b,p->center), add(c,p->center), shade(color,brightness));
}

static Vec rotate_cloud(Vec p, float cs, float sn)
{
    return (Vec){p.x*cs-p.z*sn,p.y,p.x*sn+p.z*cs};
}

static Vec ring_point(const Planet *p, Vec right, Vec across, float angle, float radius)
{
    return add(p->center,mul(add(mul(right,cosf(angle)),mul(across,sinf(angle))),radius));
}

static void draw_ring(Camera cam, const Body *body)
{
    const Planet *p = &body->planet;
    const float limits[][2] = {
        {1.23f,1.29f},{1.31f,1.40f},{1.41f,1.50f},
        {1.55f,1.63f},{1.64f,1.74f},{1.78f,1.90f}
    };
    const uint32_t warm[] = {0x8c6750,0xb99772,0xd7b88e,0x897968,0xc3a17e,0x65594f};
    const uint32_t cool[] = {0x607a83,0x95afb9,0xcad3cf,0x788b91,0x97aaa8,0x5b6b7b};
    const uint32_t *colors = body->seed%3 == 0 ? cool : warm;
    const uint32_t red_rings[] = {0x597369,0x369c8a,0x98f1b3,0x515eaa,0x8bcbd9,0x465b91};
    if (red_dimension) colors = red_rings;
    float tilt = 0.44f*cosf(body->angle);
    Vec right = {cosf(tilt),sinf(tilt),0};
    Vec across = unit(cross(right,(Vec){0,0.88f,0.47f}));
    for (size_t band = 0; band < sizeof limits/sizeof limits[0]; band++) {
        for (int i = 0; i < 52; i++) {
            float a = i*2*pi/52, b = (i+1)*2*pi/52;
            float inner = limits[band][0]*p->radius, outer = limits[band][1]*p->radius;
            Vec v0 = ring_point(p,right,across,a,inner), v1 = ring_point(p,right,across,b,inner);
            Vec v2 = ring_point(p,right,across,b,outer), v3 = ring_point(p,right,across,a,outer);
            float brightness = 0.72f+0.20f*cosf(a+1.5f);
            Vec offset = sub(mul(add(v0,v1),0.5f),p->center);
            float along_sun = dot(offset,sun_direction);
            if (along_sun < 0 && dot(offset,offset)-along_sun*along_sun < p->radius*p->radius)
                brightness *= 0.48f;
            uint32_t color = shade(colors[band],brightness);
            triangle(cam,v0,v1,v2,color);
            triangle(cam,v0,v2,v3,color);
        }
    }
}

static Vec view_direction(Camera cam, Vec p)
{
    return (Vec){dot(p,cam.right),dot(p,cam.up),dot(p,cam.forward)};
}

static uint32_t texture_blend(uint32_t a, uint32_t b, unsigned weight)
{
    unsigned rb = ((a&0xff00ffu)*(256-weight)+(b&0xff00ffu)*weight) >> 8;
    unsigned green = ((a&0x00ff00u)*(256-weight)+(b&0x00ff00u)*weight) >> 8;
    return 0xff000000u | (rb&0xff00ffu) | (green&0x00ff00u);
}

static void draw_sphere(Camera cam, const Body *body, float time, bool halo)
{
    const Planet *p = &body->planet;
    int type = body->type;
    Vec center = camera_point(cam,p->center);
    float radius = p->radius;
    float shell = type == EARTHLIKE ? 1.047f : type == ICE ? 1.027f : 1;
    float extent = halo ? radius*shell : radius;
    int left = 0, right = WIDTH-1, top = 0, bottom = HEIGHT-1;
    if (center.z > extent) {
        Screen screen = project(center);
        float span = focal*extent/(center.z-extent);
        float sx = span*(1+fabsf(center.x/center.z));
        float sy = span*(1+fabsf(center.y/center.z));
        left = (int)clamp(floorf(screen.x-sx),0,WIDTH-1);
        right = (int)clamp(ceilf(screen.x+sx),0,WIDTH-1);
        top = (int)clamp(floorf(screen.y-sy),0,HEIGHT-1);
        bottom = (int)clamp(ceilf(screen.y+sy),0,HEIGHT-1);
    }
    float radius_squared = radius*radius;
    float center_squared = dot(center,center);
    bool filter_texture = center_squared < radius_squared*(focal/5)*(focal/5);
    float surface_term = center_squared-radius_squared;
    float shell_squared = radius_squared*shell*shell;
    float shell_term = center_squared-shell_squared;
    Vec light = view_direction(cam,unit(sun_direction));
    float turn = body->angle+(type == RINGED ? time*0.022f : 0);
    float cs = cosf(turn), sn = sinf(turn);
    Vec meridian = view_direction(cam,(Vec){cs,0,sn});
    Vec east = view_direction(cam,(Vec){-sn,0,cs});
    Vec north = view_direction(cam,(Vec){0,1,0});
    int wind = (int)(fmodf(time*MAP_WIDTH*0.0086f,MAP_WIDTH)) + (int)(body->seed%MAP_WIDTH);
    uint32_t air = type == ICE ? 0x79aec6 : 0x5599db;
    for (int y = top; y <= bottom; y++) {
        float ry = (HEIGHT*0.5f-y-0.5f)/focal;
        float ay = 1+ry*ry;
        float by = ry*center.y+center.z;
        for (int x = left; x <= right; x++) {
            float rx = (x+0.5f-WIDTH*0.5f)/focal;
            float a = ay+rx*rx, b = by+rx*center.x;
            float disc = b*b-a*surface_term;
            if (halo ? disc >= 0 : disc < 0) continue;
            int index = y*WIDTH+x;
            Vec ray = {rx,ry,1};
            if (halo) {
                float outer = b*b-a*shell_term;
                if (outer <= 0) continue;
                float z = (b-sqrtf(outer))/a;
                if (z <= near_plane || 1/z <= depth[index]) continue;
                Vec closest = mul(sub(mul(ray,b/a),center),1/radius);
                float day = smoothstep((dot(closest,light)+0.34f)*1.32f);
                float density = clamp(outer/(a*(shell_squared-radius_squared)),0,1);
                float alpha = sqrtf(density)*(0.12f+0.48f*day);
                pixels[index] = mix_color(pixels[index],air,alpha);
                continue;
            }

            float root = sqrtf(disc);
            float z = (b-root)/a;
            if (z <= near_plane || 1/z <= depth[index]) continue;
            depth[index] = 1/z;
            Vec normal = mul(sub(mul(ray,z),center),1/radius);
            float sunlight = dot(normal,light);
            float u = atan2f(dot(normal,east),dot(normal,meridian));
            float v = acosf(clamp(dot(normal,north),-1,1));
            float tex_x = u*(MAP_WIDTH/(2*pi))+MAP_WIDTH-0.5f;
            float tex_y = clamp(v*(MAP_HEIGHT/pi)-0.5f,0,MAP_HEIGHT-1);
            int whole_x = (int)tex_x, ty = (int)tex_y;
            int tx = whole_x&(MAP_WIDTH-1);
            int row = ty*MAP_WIDTH, next_row = ty == MAP_HEIGHT-1 ? row : row+MAP_WIDTH;
            int next_x = (tx+1)&(MAP_WIDTH-1);
            unsigned wx = (unsigned)((tex_x-whole_x)*256);
            unsigned wy = (unsigned)((tex_y-ty)*256);
            const uint32_t *map = surface_maps[type];
            uint32_t albedo = map[row+tx];
            bool water = type == EARTHLIKE && !(albedo>>24);
            if (filter_texture) {
                uint32_t a = texture_blend(albedo,map[row+next_x],wx);
                uint32_t b = texture_blend(map[next_row+tx],map[next_row+next_x],wx);
                albedo = texture_blend(a,b,wy);
            }
            if (type == ROCKY) {
                uint32_t tint = p->colors[1];
                albedo = mix_color(albedo,tint,0.28f);
            }
            float cloud = 0;
            if (type == EARTHLIKE) {
                int cloud_x = (tx+wind)&(MAP_WIDTH-1);
                cloud = cloud_map[row+cloud_x];
                if (filter_texture) {
                    int next = (cloud_x+1)&(MAP_WIDTH-1);
                    float a = approach(cloud,cloud_map[row+next],wx/256.0f);
                    float b = approach(cloud_map[next_row+cloud_x],cloud_map[next_row+next],wx/256.0f);
                    cloud = approach(a,b,wy/256.0f);
                }
                cloud /= 255.0f;
                albedo = mix_color(albedo,0xcddbe3,cloud);
            }

            float day = fmaxf(0,sunlight);
            if (red_dimension) {
                static const uint32_t colors[] = {0xbc318a,0x68dd93,0xb9a7ff,
                                                  0xeb5499,0x40e7cd};
                uint32_t tint = colors[(body->seed+type*3u)%5];
                float grade = (((albedo>>16)&255)+((albedo>>8)&255)+(albedo&255))/765.0f;
                uint32_t chromatic = shade(tint,0.35f+grade*1.17f);
                albedo = mix_color(albedo,chromatic,0.64f);
            }
            float exposure = 0.095f+0.89f*sqrtf(day);
            uint32_t color = shade(albedo,exposure);
            if (water && day > 0) {
                Vec reflected = sub(mul(normal,2*sunlight),light);
                float shine = fmaxf(0,-dot(reflected,ray)/sqrtf(a));
                shine *= shine;
                shine *= shine;
                shine *= shine;
                shine *= shine;
                color = mix_color(color,0xcbdfeb,shine*(1-cloud)*0.34f);
            }
            if (shell > 1) {
                float limb = 1-clamp(root/(sqrtf(a)*radius),0,1);
                float scatter = limb*limb*limb*(0.15f+0.66f*smoothstep((sunlight+0.41f)*1.48f));
                color = mix_color(color,air,scatter);
            }
            pixels[index] = color;
        }
    }
}

static void draw_planet(Camera cam, const Body *body, float time)
{
    const Planet *p = &body->planet;
    if (body->type != METEORITES) {
        draw_sphere(cam,body,time,false);
        if (body->type == RINGED) draw_ring(cam,body);
        return;
    }
    float turn = body->angle+time*0.25f;
    float cs = cosf(turn), sn = sinf(turn);
    for (int i = 0; i < LAT; i += 3) {
        for (int j = 0; j < LON; j += 4) {
            int next = (j+4)%LON;
            unsigned color = (unsigned)(i+j/4+body->seed)%4;
            Vec a = mul(rotate_cloud(meteor_mesh[i][j],cs,sn),p->radius);
            Vec b = mul(rotate_cloud(meteor_mesh[i+3][j],cs,sn),p->radius);
            Vec c = mul(rotate_cloud(meteor_mesh[i+3][next],cs,sn),p->radius);
            Vec d = mul(rotate_cloud(meteor_mesh[i][next],cs,sn),p->radius);
            planet_face(cam,p,a,b,c,p->colors[color]);
            planet_face(cam,p,a,c,d,shade(p->colors[color],0.94f));
        }
    }
}

static Vec model_point(Camera pose, Vec v)
{
    return add(pose.eye,add(mul(pose.right,v.x),
               add(mul(pose.up,v.y),mul(pose.forward,v.z))));
}

static bool hostile_livery;

static void ship_face(Camera cam, Vec a, Vec b, Vec c, uint32_t color)
{
    Vec normal = unit(cross(sub(b,a),sub(c,a)));
    Vec center = mul(add(a,add(b,c)),1.0f/3);
    Vec eye = unit(sub(cam.eye,center));
    if (dot(normal,eye) < 0) normal = mul(normal,-1);
    float diffuse = fmaxf(0,dot(normal,sun_direction));
    float highlight = fmaxf(0,dot(normal,unit(add(eye,sun_direction))));
    highlight *= highlight;
    highlight *= highlight;
    highlight *= highlight;
    float light = 0.24f + 0.70f*diffuse + 0.12f*fabsf(dot(normal,cam.up))
                  + 0.22f*highlight*highlight*diffuse;
    if (hostile_livery) light = fmaxf(light,0.72f);
    triangle(cam,a,b,c,shade(color,light));
}

static uint32_t fighter_finish(uint32_t paint)
{
    if (!hostile_livery) return paint;
    if (paint == 0xd2d7d4) return 0xff8a36;
    float brightness = ((paint >> 16)&255)/255.0f;
    return mix_color(0x939fae,0xffffff,smoothstep(brightness));
}

static void aircraft_quad(Camera cam, Camera pose, Vec a, Vec b, Vec c, Vec d, uint32_t color)
{
    a = model_point(pose,a);
    b = model_point(pose,b);
    c = model_point(pose,c);
    d = model_point(pose,d);
    color = fighter_finish(color);
    ship_face(cam,a,b,c,color);
    ship_face(cam,a,c,d,color);
}

static void aircraft_panel(Camera cam, Camera pose, const Vec corners[4],
                           Vec thickness, uint32_t color)
{
    Vec upper[4], lower[4];
    for (int i = 0; i < 4; i++) {
        upper[i] = add(corners[i],thickness);
        lower[i] = sub(corners[i],thickness);
    }
    aircraft_quad(cam,pose,upper[0],upper[1],upper[2],upper[3],color);
    aircraft_quad(cam,pose,lower[3],lower[2],lower[1],lower[0],shade(color,0.84f));
    for (int i = 0; i < 4; i++) {
        int j = (i+1)%4;
        aircraft_quad(cam,pose,upper[i],lower[i],lower[j],upper[j],shade(color,0.74f));
    }
}

static Vec aircraft_ring(Vec center, float rx, float ry, float angle)
{
    return add(center,(Vec){rx*cosf(angle),ry*sinf(angle),0});
}

typedef struct { float z, y, width, height; } FighterSection;
typedef struct { Vec point; float light; } FighterVertex;

static FighterVertex fighter_vertex(Camera cam, Camera pose, const FighterSection *sections,
                            size_t index, size_t count, float angle, bool glass)
{
    FighterSection section = sections[index];
    FighterSection behind = sections[index ? index-1 : index];
    FighterSection ahead = sections[index+1 < count ? index+1 : index];
    float cs = cosf(angle), sn = sinf(angle);
    float span = ahead.z-behind.z;
    Vec tangent = {-section.width*sn,section.height*cs,0};
    Vec axial = {(ahead.width-behind.width)*cs,
                 ahead.y-behind.y+(ahead.height-behind.height)*sn,span};
    Vec normal = section.width > 0 ? unit(cross(tangent,axial)) : (Vec){0,0,1};
    Vec point = model_point(pose,(Vec){section.width*cs,section.y+section.height*sn,section.z});
    Vec world_normal = unit(sub(model_point(pose,normal),pose.eye));
    Vec eye = unit(sub(cam.eye,point));
    float diffuse = fmaxf(0,dot(world_normal,sun_direction));
    float specular = fmaxf(0,dot(world_normal,unit(add(eye,sun_direction))));
    specular *= specular;
    specular *= specular;
    specular *= specular;
    float rim = 1-clamp(dot(world_normal,eye),0,1);
    float light = glass ? 0.30f+0.38f*diffuse+0.45f*rim*rim+0.75f*specular*specular :
                    0.35f+0.69f*diffuse+0.12f*rim+0.25f*specular;
    if (hostile_livery && !glass) light = fmaxf(light,0.72f);
    return (FighterVertex){point,light};
}

static void draw_fighter_curve(Camera cam, Camera pose, const FighterSection *sections,
                           size_t count, bool glass)
{
    int sides = glass ? 12 : 20;
    float step = (glass ? pi : 2*pi)/sides;
    FighterVertex rear[21], front[21];
    for (int i = 0; i <= sides; i++)
        rear[i] = fighter_vertex(cam,pose,sections,0,count,i*step,glass);
    for (size_t section = 1; section < count; section++) {
        for (int i = 0; i <= sides; i++)
            front[i] = fighter_vertex(cam,pose,sections,section,count,i*step,glass);
        for (int i = 0; i < sides; i++) {
            uint32_t color;
            if (glass) {
                color = i == 0 || i == sides-1 ? 0x8c979d : 0x526c78;
            } else {
                color = i < sides/2 ? 0xe7e8e1 : 0xb9c2c7;
                if (section >= 4 && section <= 10 && (i == 1 || i == sides/2-2))
                    color = 0xc6d0d2;
                if (section <= 2) color = mix_color(color,0x78838a,0.36f);
                if (section >= 11) color = i < sides/2 ? 0xd7dcd9 : 0xa2adb3;
                float patina = 0.97f+0.026f*sinf(section*1.72f+i*0.52f);
                color = shade(color,section == 10 ? patina*0.88f : patina);
            }
            if (!glass) color = fighter_finish(color);
            float a[] = {rear[i].light,rear[i+1].light,front[i+1].light};
            float b[] = {rear[i].light,front[i+1].light,front[i].light};
            triangle_shaded(cam,rear[i].point,rear[i+1].point,front[i+1].point,color,a);
            triangle_shaded(cam,rear[i].point,front[i+1].point,front[i].point,color,b);
        }
        memcpy(rear,front,(sides+1)*sizeof *rear);
    }
}

static void draw_fighter_fuselage(Camera cam, Camera pose)
{
    static const FighterSection sections[] = {
        {-5.28f,-0.045f,0.65f,0.60f}, {-4.68f,-0.025f,0.73f,0.64f},
        {-3.65f,-0.025f,0.98f,0.59f}, {-2.15f,-0.03f,1.11f,0.60f},
        {-0.42f,0,1.14f,0.63f}, {0.72f,0.02f,0.98f,0.63f},
        {1.86f,0.06f,0.74f,0.56f}, {2.79f,0.06f,0.63f,0.48f},
        {3.47f,0.04f,0.54f,0.41f}, {3.93f,0,0.46f,0.34f},
        {4.43f,-0.043f,0.43f,0.219f}, {4.93f,-0.084f,0.30f,0.132f},
        {5.36f,-0.11f,0.19f,0.069f}, {5.65f,-0.125f,0.09f,0.031f},
        {5.79f,-0.13f,0,0}
    };
    draw_fighter_curve(cam,pose,sections,sizeof sections/sizeof sections[0],false);
}

static void draw_fighter_canopy(Camera cam, Camera pose)
{
    static const FighterSection sections[] = {
        {0.38f,0.60f,0.14f,0.02f}, {0.85f,0.57f,0.34f,0.23f},
        {1.41f,0.49f,0.48f,0.52f}, {2.10f,0.45f,0.54f,0.69f},
        {2.70f,0.42f,0.47f,0.61f}, {3.21f,0.36f,0.37f,0.37f},
        {3.68f,0.31f,0.17f,0.09f}, {3.85f,0.30f,0.07f,0.02f}
    };
    draw_fighter_curve(cam,pose,sections,sizeof sections/sizeof sections[0],true);
}

static void draw_fighter_intake(Camera cam, Camera pose)
{
    Vec front = {0,-0.74f,2.50f};
    Vec throat = {0,-0.72f,2.18f};
    Vec back = {0,-0.63f,-1.30f};
    Vec dark = model_point(pose,(Vec){0,-0.71f,2.26f});
    for (int i = 0; i < 12; i++) {
        float a = i*pi/6, b = (i+1)*pi/6;
        Vec f0 = aircraft_ring(front,0.69f,0.40f,a), f1 = aircraft_ring(front,0.69f,0.40f,b);
        Vec b0 = aircraft_ring(back,0.53f,0.26f,a), b1 = aircraft_ring(back,0.53f,0.26f,b);
        Vec r0 = aircraft_ring(front,0.57f,0.29f,a), r1 = aircraft_ring(front,0.57f,0.29f,b);
        Vec t0 = aircraft_ring(throat,0.41f,0.21f,a), t1 = aircraft_ring(throat,0.41f,0.21f,b);
        aircraft_quad(cam,pose,f0,f1,b1,b0,0x4c575e);
        aircraft_quad(cam,pose,f0,r0,r1,f1,0x69757a);
        aircraft_quad(cam,pose,r0,t0,t1,r1,0x283740);
        triangle(cam,model_point(pose,t0),model_point(pose,t1),dark,0xff0d151e);
    }
}

static void aircraft_emissive(Camera cam, Camera pose, Vec a, Vec b, Vec c, Vec d, uint32_t color)
{
    a = model_point(pose,a);
    b = model_point(pose,b);
    c = model_point(pose,c);
    d = model_point(pose,d);
    triangle(cam,a,b,c,color);
    triangle(cam,a,c,d,color);
}

static void fighter_exhaust_glow(Camera cam, Vec position, float flame)
{
    Vec view = camera_point(cam,position);
    if (view.z <= near_plane) return;
    Screen screen = project(view);
    float radius = fminf(24,0.74f*focal*screen.inv_z);
    int left = (int)fmaxf(0,floorf(screen.x-radius));
    int right = (int)fminf(WIDTH-1,ceilf(screen.x+radius));
    int top = (int)fmaxf(0,floorf(screen.y-radius));
    int bottom = (int)fminf(HEIGHT-1,ceilf(screen.y+radius));
    for (int y = top; y <= bottom; y++) {
        for (int x = left; x <= right; x++) {
            int index = y*WIDTH+x;
            if (depth[index] > screen.inv_z*1.03f) continue;
            float dx = (x+0.5f-screen.x)/radius;
            float dy = (y+0.5f-screen.y)/radius;
            float falloff = fmaxf(0,1-dx*dx-dy*dy);
            if (falloff <= 0) continue;
            pixels[index] = mix_color(pixels[index],0x54a5cf,falloff*falloff*flame*0.14f);
        }
    }
}

static void draw_fighter_exhaust(Camera cam, Camera pose, float flame, float time)
{
    Vec collar = {0,-0.045f,-5.18f};
    Vec hinge = {0,-0.045f,-5.43f};
    Vec exit = {0,-0.045f,-6.05f};
    Vec inside = {0,-0.045f,-5.47f};
    Vec core = model_point(pose,inside);
    float aperture = 0.49f+0.087f*clamp(flame,0,1.35f);
    float flicker = 0.17f*sinf(time*67)+0.12f*sinf(time*91);
    float exhaust = flame*(3.65f+flicker);
    Vec front = add(exit,(Vec){0,0,-0.22f*exhaust});
    Vec narrow = add(exit,(Vec){0,0,-0.38f*exhaust});
    Vec wave = add(exit,(Vec){0,0,-0.56f*exhaust});
    Vec tail = add(exit,(Vec){0,0,-exhaust});
    for (int i = 0; i < 16; i++) {
        float a = i*pi/8, b = (i+1)*pi/8, gap = 0.018f;
        Vec f0 = aircraft_ring(collar,0.696f,0.67f,a), f1 = aircraft_ring(collar,0.696f,0.67f,b);
        Vec h0 = aircraft_ring(hinge,0.705f,0.69f,a), h1 = aircraft_ring(hinge,0.705f,0.69f,b);
        Vec e0 = aircraft_ring(exit,aperture,aperture,a+gap);
        Vec e1 = aircraft_ring(exit,aperture,aperture,b-gap);
        Vec r0 = aircraft_ring(exit,aperture-0.085f,aperture-0.085f,a);
        Vec r1 = aircraft_ring(exit,aperture-0.085f,aperture-0.085f,b);
        aircraft_quad(cam,pose,f0,f1,h1,h0,0x30383d);
        aircraft_quad(cam,pose,h0,h1,e1,e0,i%2 ? 0x535e62 : 0x666762);
        aircraft_quad(cam,pose,e0,r0,r1,e1,0x3c3e3f);
        triangle(cam,model_point(pose,r0),model_point(pose,r1),core,
                 flame > 0.04f ? 0xff8ad1ea : 0xff202932);
        if (flame <= 0.04f) continue;
        Vec a0 = aircraft_ring(front,0.41f,0.41f,a), a1 = aircraft_ring(front,0.41f,0.41f,b);
        Vec n0 = aircraft_ring(narrow,0.24f,0.24f,a), n1 = aircraft_ring(narrow,0.24f,0.24f,b);
        Vec w0 = aircraft_ring(wave,0.32f,0.32f,a), w1 = aircraft_ring(wave,0.32f,0.32f,b);
        aircraft_emissive(cam,pose,r0,r1,a1,a0,i%2 ? 0xff8fd6ee : 0xffa9e3f4);
        aircraft_emissive(cam,pose,a0,a1,n1,n0,0xff459fcf);
        aircraft_emissive(cam,pose,n0,n1,w1,w0,0xff327fb9);
        triangle(cam,model_point(pose,w0),model_point(pose,w1),model_point(pose,tail),0xff215c99);
    }
    if (flame > 0.04f) fighter_exhaust_glow(cam,model_point(pose,front),flame);
}

static void draw_fighter_booster(Camera cam, Camera pose, float x, float flame, float time)
{
    const float z[] = {0.72f,0.37f,-0.05f,-2.62f,-3.18f,-3.70f};
    const float radius[] = {0.27f,0.51f,0.53f,0.48f,0.37f,0.31f};
    const uint32_t metal[] = {0xd4d8d5,0xa7b3b8,0xe3e6e1,0x9ca8af,0x707e87};
    const float y = 0.39f;
    for (int i = 0; i < 10; i++) {
        float a = i*pi/5, b = (i+1)*pi/5;
        for (int j = 0; j < 5; j++) {
            Vec start = {x,y,z[j]}, end = {x,y,z[j+1]};
            aircraft_quad(cam,pose,aircraft_ring(start,radius[j],radius[j],a),
                          aircraft_ring(start,radius[j],radius[j],b),
                          aircraft_ring(end,radius[j+1],radius[j+1],b),
                          aircraft_ring(end,radius[j+1],radius[j+1],a),metal[j]);
        }
        Vec mouth = {x,y,z[0]}, exit = {x,y,z[5]};
        Vec front_a = model_point(pose,aircraft_ring(mouth,0.27f,0.27f,a));
        Vec front_b = model_point(pose,aircraft_ring(mouth,0.27f,0.27f,b));
        triangle(cam,front_a,front_b,model_point(pose,mouth),0xff28292b);
        Vec rear_a = model_point(pose,aircraft_ring(exit,0.24f,0.24f,a));
        Vec rear_b = model_point(pose,aircraft_ring(exit,0.24f,0.24f,b));
        exit.z -= flame*(0.78f+0.12f*sinf(time*51+x));
        triangle(cam,rear_a,rear_b,model_point(pose,exit),
                 flame > 0.04f ? 0xffb7f4ff : 0xff33383d);
    }
}

static void draw_spacefighter_wing(Camera cam, Camera pose, int side, float bank, float elevator, float time)
{
    const Vec chine[] = {
        {0.40f*side,0.12f,4.18f},{1.37f*side,0.10f,1.56f},
        {2.03f*side,0.12f,-1.94f},{0.74f*side,0.08f,-2.36f}
    };
    const Vec wing[] = {
        {1.09f*side,0.08f,1.38f},{4.58f*side,0.04f,-0.56f},
        {4.30f*side,0.04f,-2.33f},{1.04f*side,0.08f,-2.61f}
    };
    const Vec control[] = {
        {1.17f*side,0.08f,-2.61f},{4.32f*side,0.05f,-2.30f},
        {4.19f*side,0.04f+bank*side*0.34f,-2.60f},
        {1.20f*side,0.08f+bank*side*0.34f,-2.91f}
    };
    Vec tailplane[] = {
        {0.69f*side,0.03f,-3.20f},{2.54f*side,0.08f,-4.43f},
        {2.49f*side,0.08f,-5.00f},{0.62f*side,0.03f,-5.22f}
    };
    Vec elevator_panel[] = {
        add(tailplane[1],mul(sub(tailplane[2],tailplane[1]),0.40f)),
        tailplane[2], tailplane[3],
        add(tailplane[0],mul(sub(tailplane[3],tailplane[0]),0.76f))
    };
    tailplane[2] = elevator_panel[0];
    tailplane[3] = elevator_panel[3];
    float elevator_cos = cosf(elevator), elevator_sin = sinf(elevator);
    for (int i = 1; i <= 2; i++) {
        Vec hinge = elevator_panel[i == 1 ? 0 : 3];
        Vec edge = sub(elevator_panel[i],hinge);
        elevator_panel[i].y = hinge.y+edge.y*elevator_cos-edge.z*elevator_sin;
        elevator_panel[i].z = hinge.z+edge.z*elevator_cos+edge.y*elevator_sin;
    }
    const Vec fin[] = {
        {0.84f*side,0.26f,-2.49f},{1.72f*side,1.83f,-3.97f},
        {1.86f*side,1.78f,-4.83f},{1.04f*side,0.24f,-4.88f}
    };
    const Vec panel[] = {
        {2.37f*side,0.142f,0.48f},{3.75f*side,0.129f,-0.29f},
        {4.02f*side,0.122f,-2.21f},{2.63f*side,0.139f,-2.36f}
    };
    aircraft_panel(cam,pose,chine,(Vec){0,0.088f,0},0xc5cece);
    aircraft_panel(cam,pose,wing,(Vec){0,0.070f,0},0xe7e9e3);
    aircraft_panel(cam,pose,control,(Vec){0,0.055f,0},0xa8b5bd);
    aircraft_panel(cam,pose,tailplane,(Vec){0,0.067f,0},0xd2d8d7);
    aircraft_panel(cam,pose,elevator_panel,(Vec){0,0.067f,0},0xa8b5bd);
    aircraft_panel(cam,pose,fin,(Vec){0.058f,0,0},0xc4cdcf);
    aircraft_quad(cam,pose,panel[0],panel[1],panel[2],panel[3],0xd2d7d4);
    Vec seam_start = add(panel[0],mul(sub(panel[1],panel[0]),0.64f));
    Vec seam_end = add(panel[3],mul(sub(panel[2],panel[3]),0.64f));
    Vec seam = sub(seam_end,seam_start);
    Vec offset = {side*0.035f,0.008f,0};
    seam_start.y += 0.006f;
    for (int i = 0; i < 10; i++) {
        Vec a = add(seam_start,mul(seam,i/10.0f));
        Vec b = add(seam_start,mul(seam,(i+0.73f)/10));
        aircraft_quad(cam,pose,a,b,add(b,offset),add(a,offset),i%2 ? 0x8b9aa3 : 0xa8b4b8);
    }
    aircraft_emissive(cam,pose,(Vec){side*4.18f,0.118f,-1.06f},
        (Vec){side*4.23f,0.118f,-1.08f},(Vec){side*4.27f,0.118f,-1.50f},
        (Vec){side*4.22f,0.118f,-1.48f},0xff6497b8);
    float x = side*1.72f;
    if (fmodf(time+side*0.11f+1.6f,1.52f) < 0.19f) {
        Vec a = model_point(pose,(Vec){x,1.84f,-3.97f});
        Vec b = model_point(pose,(Vec){x+side*0.12f,1.82f,-4.16f});
        Vec c = model_point(pose,(Vec){x,1.72f,-4.17f});
        triangle(cam,a,b,c,side < 0 ? 0xffe3796e : 0xff8adfbc);
    }
}

static Vec rcs_ring(Vec port, Vec axis, float offset, float radius, float angle)
{
    float radial = radius*cosf(angle);
    return add(add(port,mul(axis,offset)),
               (Vec){radial*fabsf(axis.y),radial*fabsf(axis.x),radius*sinf(angle)});
}

static void draw_rcs_nozzle(Camera cam, Camera pose, Vec port, Vec axis,
                            float thrust, bool commanded, float time)
{
    bool firing = thrust > 0.03f;
    Vec chamber = model_point(pose,add(port,mul(axis,0.10f)));
    float plume = 0.30f+thrust*(0.55f+0.09f*sinf(time*53+port.z));
    Vec tip = model_point(pose,add(port,mul(axis,plume)));
    uint32_t core = firing ? mix_color(0x272b30,0xffffff,thrust) : 0xff191f27;
    for (int face = 0; face < 8; face++) {
        float a = face*pi/4, b = (face+1)*pi/4;
        Vec rim_a = rcs_ring(port,axis,0.24f,0.16f,a);
        Vec rim_b = rcs_ring(port,axis,0.24f,0.16f,b);
        Vec mouth_a = rcs_ring(port,axis,0.24f,0.11f,a);
        Vec mouth_b = rcs_ring(port,axis,0.24f,0.11f,b);
        aircraft_quad(cam,pose,rcs_ring(port,axis,-0.18f,0.20f,a),
                      rcs_ring(port,axis,-0.18f,0.20f,b),rim_b,rim_a,0x899aa3);
        aircraft_quad(cam,pose,rim_a,rim_b,mouth_b,mouth_a,0xd3dad8);
        Vec outer_a = model_point(pose,mouth_a), outer_b = model_point(pose,mouth_b);
        triangle(cam,outer_a,outer_b,chamber,core);
        if (firing && commanded)
            triangle(cam,outer_a,outer_b,tip,face%2 ? 0xffe6e9ed : 0xffffffff);
    }
}

static void draw_rcs(Camera cam, Camera pose, const Ship *ship, float time)
{
    float yaw = ship ? ship->yaw_thrust : 0;
    float pitch = ship ? ship->pitch_thrust : 0;
    const Vec yaw_ports[] = {{0.93f,0.17f,2.77f},{3.66f,0.26f,-1.89f}};
    for (int side = -1; side <= 1; side += 2) {
        for (int i = 0; i < 2; i++) {
            Vec port = yaw_ports[i];
            port.x *= side;
            draw_rcs_nozzle(cam,pose,port,(Vec){side,0,0},
                            fmaxf(0,side*(i == 0 ? -yaw : yaw)),ship && ship->yaw_commanded,time);
        }
        // Split the rear pitch thrust symmetrically so it produces no roll.
        Vec axis = {0,side,0};
        draw_rcs_nozzle(cam,pose,(Vec){0,0.10f+side*0.27f,3.54f},axis,
                        fmaxf(0,-side*pitch),ship && ship->pitch_commanded,time);
        for (int wing = -1; wing <= 1; wing += 2)
            draw_rcs_nozzle(cam,pose,(Vec){wing*3.18f,0.08f+side*0.14f,-2.05f},axis,
                            0.5f*fmaxf(0,side*pitch),ship && ship->pitch_commanded,time);
    }
}

static void draw_fighter(Camera cam, Camera pose, float bank, float flame, float time,
                         const Ship *ship)
{
    float elevator = ship ? ship->elevator : 0;
    draw_fighter_fuselage(cam,pose);
    draw_fighter_intake(cam,pose);
    draw_fighter_canopy(cam,pose);
    draw_spacefighter_wing(cam,pose,-1,bank,elevator,time);
    draw_spacefighter_wing(cam,pose,1,bank,elevator,time);
    draw_fighter_booster(cam,pose,-1.69f,flame,time);
    draw_fighter_booster(cam,pose,1.69f,flame,time);
    draw_fighter_exhaust(cam,pose,flame,time);
    draw_rcs(cam,pose,ship,time);
}

static void draw_spacefighter(Camera cam, Camera pose, float bank, float flame, float time)
{
    rotate_axes(&pose.right,&pose.up,bank);
    draw_fighter(cam,pose,bank,flame,time,NULL);
}

static void draw_box(Camera cam, Vec center, Vec x, Vec y, Vec z, uint32_t color)
{
    static const unsigned faces[][4] = {
        {0,1,3,2}, {4,6,7,5}, {0,4,5,1}, {2,3,7,6}, {0,2,6,4}, {1,5,7,3}
    };
    Vec v[8];
    for (int i = 0; i < 8; i++)
        v[i] = add(center,add(mul(x,i&1 ? 1 : -1),
                              add(mul(y,i&2 ? 1 : -1),mul(z,i&4 ? 1 : -1))));
    for (size_t i = 0; i < sizeof faces/sizeof faces[0]; i++) {
        const unsigned *f = faces[i];
        ship_face(cam,v[f[0]],v[f[1]],v[f[2]],color);
        ship_face(cam,v[f[0]],v[f[2]],v[f[3]],color);
    }
}

typedef struct { float z, width, height; } HullSection;
static const Vec wreck_bevel[] = {
    {-0.75f,-1,0},{0.75f,-1,0},{1,-0.60f,0},{1,0.61f,0},
    {0.71f,1,0},{-0.71f,1,0},{-1,0.61f,0},{-1,-0.60f,0},
};

static Camera wreck_pose(const Body *body, bool stern, float time)
{
    float scale = body->planet.radius/145;
    float angle = body->angle+(stern ? -0.22f : 0);
    Vec forward = unit((Vec){-sinf(angle),stern ? -0.14f : 0.06f,cosf(angle)});
    Vec right = unit(cross((Vec){0,1,0},forward));
    Vec up = cross(forward,right);
    float roll = (stern ? -0.23f : 0.12f)+0.10f*sinf(body->angle*1.35f);
    Camera pose = {body->planet.center,
        mul(add(mul(right,cosf(roll)),mul(up,sinf(roll))),scale),
        mul(sub(mul(up,cosf(roll)),mul(right,sinf(roll))),scale),mul(forward,scale)};
    if (stern) {
        float drift = 2*sinf(time*0.12f+(body->seed%21));
        pose.eye = model_point(pose,(Vec){9+drift,-13,-22});
    }
    return pose;
}

static void wreck_box(Camera cam, Camera pose, Vec pos, Vec size, uint32_t color)
{
    draw_box(cam,model_point(pose,pos),mul(pose.right,size.x),
             mul(pose.up,size.y),mul(pose.forward,size.z),color);
}

static Vec hull_vertex(HullSection section, int side, float tear)
{
    Vec bevel = wreck_bevel[side];
    return (Vec){bevel.x*section.width,bevel.y*section.height,section.z+tear};
}

static void wreck_hull(Camera cam, Camera pose, const HullSection *sections, size_t count,
                       bool stern, uint32_t seed)
{
    static const uint32_t steel[] = {
        0x4a5056,0x596068,0x9ca49a,0xb5b8a8,
        0xa6ad9e,0x888f89,0xa0a89f,0x525a5c
    };
    float torn[8];
    for (int i = 0; i < 8; i++) torn[i] = (fraction((uint64_t)seed+i)-0.5f)*19;
    size_t broken = stern ? count-1 : 0;
    for (size_t section = 1; section < count; section++) {
        for (int side = 0; side < 8; side++) {
            int next = (side+1)%8;
            Vec a = hull_vertex(sections[section-1],side,section-1 == broken ? torn[side] : 0);
            Vec b = hull_vertex(sections[section-1],next,section-1 == broken ? torn[next] : 0);
            Vec c = hull_vertex(sections[section],next,section == broken ? torn[next] : 0);
            Vec d = hull_vertex(sections[section],side,section == broken ? torn[side] : 0);
            aircraft_quad(cam,pose,a,b,c,d,shade(steel[side],0.88f+0.12f*(section%2)));
        }
    }
    HullSection edge = sections[broken];
    for (int side = 0; side < 8; side++) {
        int next = (side+1)%8;
        Vec outer_a = hull_vertex(edge,side,torn[side]);
        Vec outer_b = hull_vertex(edge,next,torn[next]);
        Vec inner_a = {outer_a.x*0.78f,outer_a.y*0.76f,outer_a.z+(stern ? -5 : 5)};
        Vec inner_b = {outer_b.x*0.78f,outer_b.y*0.76f,outer_b.z+(stern ? -5 : 5)};
        aircraft_quad(cam,pose,outer_a,outer_b,inner_b,inner_a,
                      side%2 ? 0x6a4839 : 0x945f45);
        float recess = edge.z+(stern ? -16 : 16);
        Vec back_a = {inner_a.x,inner_a.y,recess}, back_b = {inner_b.x,inner_b.y,recess};
        aircraft_quad(cam,pose,inner_a,inner_b,back_b,back_a,0x382e2a);
        ship_face(cam,model_point(pose,back_a),model_point(pose,back_b),
                  model_point(pose,(Vec){0,0,recess}),0x171b1c);
    }
    wreck_box(cam,pose,(Vec){0,-5,edge.z},(Vec){12,1,7},0x736158);
    wreck_box(cam,pose,(Vec){0,1,edge.z+(stern ? -4 : 4)},(Vec){1.4f,8,7},0x896a55);
    HullSection closed = sections[stern ? 0 : count-1];
    for (int side = 0; side < 8; side++)
        ship_face(cam,model_point(pose,hull_vertex(closed,side,0)),
                  model_point(pose,hull_vertex(closed,(side+1)%8,0)),
                  model_point(pose,(Vec){0,0,closed.z}),steel[side]);
}

static void wreck_engine(Camera cam, Camera stern, float x)
{
    Vec mouth = {x,-3,-89}, root = {x,-3,-59}, baffle = {x,-3,-83};
    for (int side = 0; side < 8; side++) {
        float a = side*pi/4, b = (side+1)*pi/4;
        Vec m0 = aircraft_ring(mouth,11,10,a), m1 = aircraft_ring(mouth,11,10,b);
        Vec r0 = aircraft_ring(root,7,7,a), r1 = aircraft_ring(root,7,7,b);
        Vec i0 = aircraft_ring(mouth,8.5f,7.5f,a), i1 = aircraft_ring(mouth,8.5f,7.5f,b);
        aircraft_quad(cam,stern,m0,m1,r1,r0,side%2 ? 0x67696b : 0x9b9790);
        aircraft_quad(cam,stern,m0,i0,i1,m1,0x877666);
        ship_face(cam,model_point(stern,i0),model_point(stern,i1),model_point(stern,baffle),0x302a29);
    }
}

static void wreck_tank(Camera cam, Camera bow, float x)
{
    const Vec centers[] = {{x,-1,33},{x,-1,38},{x,-1,57},{x,-1,62}};
    const float radii[] = {2,5.5f,5.5f,2};
    for (int side = 0; side < 10; side++) {
        float a = side*pi/5, b = (side+1)*pi/5;
        for (int section = 1; section < 4; section++) {
            Vec start = centers[section-1], end = centers[section];
            float r0 = radii[section-1], r1 = radii[section];
            uint32_t color = section == 2 ? 0xb9aa85 : 0x736751;
            aircraft_quad(cam,bow,aircraft_ring(start,r0,r0,a),aircraft_ring(start,r0,r0,b),
                          aircraft_ring(end,r1,r1,b),aircraft_ring(end,r1,r1,a),color);
        }
    }
    wreck_box(cam,bow,(Vec){x,4.35f,42},(Vec){2.4f,0.64f,1.9f},0xc1773e);
    wreck_box(cam,bow,(Vec){x,4.35f,54},(Vec){2.4f,0.64f,1.9f},0xc1773e);
}

static void draw_wreck_cargo(Camera cam, Camera bow, uint32_t seed, bool detail)
{
    static const uint32_t containers[] = {0xbc693e,0x68878e,0xb19d69,0x54605c};
    for (int bay = 0; bay < 4; bay++) {
        float z = 26+bay*12;
        wreck_box(cam,bow,(Vec){0,-5,z},(Vec){26,1.3f,1.45f},0x62706d);
        for (int side = -1; side <= 1; side += 2) {
            wreck_box(cam,bow,(Vec){side*24,-2,z},(Vec){1.2f,3.8f,1.15f},0x88938b);
            if (seed%3 == 1 || (seed%3 == 2 && bay != 1)) continue;
            if ((bay == 0 || bay == 2) && side == 1) continue;
            uint32_t color = containers[(seed+bay+(side == 1 ? 2 : 0))%4];
            wreck_box(cam,bow,(Vec){side*20,0,z+4},(Vec){5.3f,4.7f,4.8f},color);
            if (detail) {
                for (int rib = -1; rib <= 1; rib++)
                    wreck_box(cam,bow,(Vec){side*20,0,z+4+rib*3.1f},
                              (Vec){5.45f,4.85f,0.28f},shade(color,0.68f));
            }
        }
    }
    if (seed%3 == 1) wreck_tank(cam,bow,-20);
}

static void draw_wreck_bridge(Camera cam, Camera bow, float time, uint32_t seed, bool detail)
{
    wreck_box(cam,bow,(Vec){0,10,82},(Vec){10,5.4f,10},0x687775);
    wreck_box(cam,bow,(Vec){0,16,85},(Vec){16,4.2f,7},0xc5c3ae);
    wreck_box(cam,bow,(Vec){0,20.2f,83},(Vec){12,0.7f,4},0x929d96);
    wreck_box(cam,bow,(Vec){0,22.4f,80},(Vec){1.2f,3.5f,1.2f},0x7d8583);
    wreck_box(cam,bow,(Vec){0,26,80},(Vec){5,0.5f,1},0x869089);
    for (int side = -1; side <= 1; side += 2) {
        float x = side*16.02f;
        aircraft_quad(cam,bow,(Vec){x,12.5f,78.2f},(Vec){x,16.3f,78.2f},
                      (Vec){x,16.3f,83.8f},(Vec){x,12.5f,82},0xd88447);
        aircraft_quad(cam,bow,(Vec){x,12.5f,83.4f},(Vec){x,16.3f,85.2f},
                      (Vec){x,16.3f,87},(Vec){x,12.5f,85.2f},0x503b31);
    }
    if (!detail) return;
    for (int pane = -3; pane <= 3; pane++) {
        float x = pane*3.9f;
        aircraft_quad(cam,bow,(Vec){x-1.6f,15,92.03f},(Vec){x+1.6f,15,92.03f},
                      (Vec){x+1.3f,18.3f,92.03f},(Vec){x-1.3f,18.3f,92.03f},0x263e48);
    }
    if (fmodf(time+seed%9,3.7f) < 0.16f) {
        Vec light = model_point(bow,(Vec){0,27,80});
        Vec u = mul(cam.up,1.35f), r = mul(cam.right,1.35f);
        triangle(cam,add(light,u),add(light,r),sub(light,u),0xffff5438);
        triangle(cam,add(light,u),sub(light,r),sub(light,u),0xffff5438);
    }
}

static void draw_wreck_debris(Camera cam, Camera bow, uint32_t seed, float time)
{
    for (int i = 0; i < 15; i++) {
        uint64_t key = (uint64_t)seed+i*41u;
        float age = time*(0.092f+0.015f*(i%4))+i*1.7f;
        Vec position = {(fraction(key)-0.5f)*133+cosf(age)*9,
                        (fraction(key+1)-0.5f)*95+sinf(age)*7,
                        -15+(fraction(key+2)-0.5f)*138};
        float size = 0.7f+3.4f*fraction(key+3);
        Camera fragment = bow;
        fragment.eye = model_point(bow,position);
        fragment.right = add(mul(bow.right,cosf(age)),mul(bow.up,sinf(age)));
        fragment.up = sub(mul(bow.up,cosf(age)),mul(bow.right,sinf(age)));
        wreck_box(cam,fragment,(Vec){0,0,0},(Vec){size,0.7f*size,1.4f*size},
                  i%4 == 0 ? 0xab673e : 0x758486);
    }
}

static void draw_derelict(Camera cam, const Body *body, float time, bool detail)
{
    Camera bow = wreck_pose(body,false,time);
    Camera stern = wreck_pose(body,true,time);
    static const HullSection forward_hull[] = {
        {15,12,8}, {28,15,9}, {66,16,9}, {79,20,11}, {92,17,9}, {104,10,5}
    };
    static const HullSection rear_hull[] = {
        {-77,17,11}, {-64,23,13}, {-42,22,12}, {-34,12,8}, {-23,12,8}
    };
    wreck_hull(cam,bow,forward_hull,sizeof forward_hull/sizeof forward_hull[0],false,body->seed);
    wreck_hull(cam,stern,rear_hull,sizeof rear_hull/sizeof rear_hull[0],true,body->seed^0x2a72u);
    draw_wreck_cargo(cam,bow,body->seed,detail);
    draw_wreck_bridge(cam,bow,time,body->seed,detail);
    wreck_engine(cam,stern,-18);
    if (body->seed%3 != 2) wreck_engine(cam,stern,18);
    else wreck_box(cam,stern,(Vec){18,-3,-67},(Vec){5,5,6},0x74503c);
    wreck_box(cam,stern,(Vec){0,15,-58},(Vec){13,3,11},0x96948a);
    if (detail) {
        for (int i = 0; i < 6; i++)
            wreck_box(cam,stern,(Vec){0,18.3f,-67+i*3.6f},(Vec){9,0.65f,0.7f},0x514b44);
        draw_wreck_debris(cam,bow,body->seed,time);
    }
}

static bool world_visible(Vec view, float extent)
{
    return dot(view,view) <= (3550+extent)*(3550+extent) && view.z >= -extent &&
           fabsf(view.x) <= view.z*1.19f+extent*1.56f &&
           fabsf(view.y) <= view.z*0.67f+extent*1.21f;
}

static float planet_draw_scale(PlanetAppearance *state, float distance, float time)
{
    const float hidden = 3260, full = 2780;
    if (state->distance <= 0) state->approaching = 1;
    else {
        bool arriving = distance < state->distance-0.015f;
        float rate = arriving ? 8 : 26;
        float weight = 1-expf(-rate*clamp(time-state->time,0,0.25f));
        state->approaching = approach(state->approaching,arriving,weight);
    }
    state->distance = distance;
    state->time = time;
    float visibility = clamp((hidden-distance)/(hidden-full),0,1);
    float scale = smoothstep(visibility*1.5f);
    float bounce = smoothstep((visibility-0.60f)*5)*
                   (1-smoothstep((visibility-0.80f)*5));
    return scale+0.12f*bounce*state->approaching;
}

static void draw_world(Camera cam, Vec observer, float time)
{
    Body atmospheres[BODY_COUNT];
    size_t atmosphere_count = 0;
    for (size_t i = 0; i < body_count; i++) {
        Body body = bodies[i];
        if (body.appearance) {
            float distance = length(sub(body.planet.center,observer));
            body.planet.radius *= planet_draw_scale(body.appearance,distance,time);
            if (body.planet.radius < 0.2f) continue;
        }
        float radius = body.planet.radius;
        float extent = radius*(body.type == RINGED ? 1.93f : 1.35f);
        Vec view = camera_point(cam,body.planet.center);
        if (!world_visible(view,extent)) continue;
        if (body.type == DERELICT)
            draw_derelict(cam,&body,time,radius*focal/fmaxf(view.z,1) >= 13);
        else
            draw_planet(cam,&body,time);
        if (body.type == EARTHLIKE || body.type == ICE)
            atmospheres[atmosphere_count++] = body;
    }
    for (size_t i = 0; i < atmosphere_count; i++)
        draw_sphere(cam,&atmospheres[i],time,true);
}

static float surface_radius(const Body *body)
{
    return body->planet.radius*(1.003f+terrain_roughness(body->type));
}

static float box_distance(Vec point, Vec center, Vec half_size)
{
    Vec delta = sub(point,center);
    return length((Vec){fmaxf(0,fabsf(delta.x)-half_size.x),
                        fmaxf(0,fabsf(delta.y)-half_size.y),
                        fmaxf(0,fabsf(delta.z)-half_size.z)});
}

typedef struct { Vec center, half; uint32_t color; } HangarPanel;
static const HangarPanel hangar_shell[] = {
    {{-52,1,13},{3,29,60},0x303d4b}, {{52,1,13},{3,29,60},0x303d4b},
    {{0,-29,13},{55,3,60},0x253340}, {{0,31,13},{55,3,60},0x273440},
    {{0,1,-49},{55,32,2},0x1d2934}
};

static bool hangar_position(Vec *center)
{
    if (red_dimension || origin.x < -1 || origin.x > 1 || origin.y < -1 ||
        origin.y > 1 || origin.z < -1 || origin.z > 1) return false;
    *center = (Vec){-origin.x*CHUNK_SIZE,-origin.y*CHUNK_SIZE,-origin.z*CHUNK_SIZE};
    return true;
}

static float hangar_distance(Vec position, Vec *normal)
{
    Vec center;
    if (!hangar_position(&center)) return INFINITY;
    static const Vec inward[] = {{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1}};
    Vec local = sub(position,center);
    float nearest = INFINITY;
    for (size_t i = 0; i < sizeof hangar_shell/sizeof hangar_shell[0]; i++) {
        float distance = box_distance(local,hangar_shell[i].center,hangar_shell[i].half);
        if (distance < nearest) {
            nearest = distance;
            if (normal) *normal = inward[i];
        }
    }
    return nearest;
}

static float wreck_distance(const Body *body, Vec position, float time)
{
    const float scale = body->planet.radius/145;
    Camera bow = wreck_pose(body,false,time);
    Camera stern = wreck_pose(body,true,time);
    Vec a = mul(camera_point(bow,position),1/(scale*scale));
    Vec b = mul(camera_point(stern,position),1/(scale*scale));
    float distance = box_distance(a,(Vec){0,0,59},(Vec){15,8,45});
    distance = fminf(distance,box_distance(a,(Vec){0,0,47},(Vec){25,5,21}));
    distance = fminf(distance,box_distance(a,(Vec){0,14,85},(Vec){16,6,9}));
    distance = fminf(distance,box_distance(b,(Vec){0,0,-53},(Vec){18,11,30}));
    if (body->seed%3 != 2)
        distance = fminf(distance,box_distance(b,(Vec){18,-3,-74},(Vec){11,10,15}));
    distance = fminf(distance,box_distance(b,(Vec){-18,-3,-74},(Vec){11,10,15}));
    return distance*scale;
}

static float body_distance(const Body *body, Vec position, float time)
{
    float radial = length(sub(position,body->planet.center));
    if (body->type != DERELICT) return radial-surface_radius(body);
    if (radial > body->planet.radius*1.35f+40) return radial-body->planet.radius;
    return wreck_distance(body,position,time);
}

static Vec missile_launcher(const Ship *ship)
{
    float side = ship->missiles_used%2 ? 2.85f : -2.85f;
    return model_point(orientation(ship),(Vec){side,-0.52f,1.65f});
}

static bool fire_missile(Ship *ship, Vec aim)
{
    if (ship->dead || ship->missiles_used >= MISSILE_CAPACITY ||
        ship->reload_time > 0 || ship->fire_cooldown > 0) return false;
    for (int i = 0; i < MISSILE_SLOTS; i++) {
        Missile *missile = &ship->missiles[i];
        if (missile->state != MISSILE_FREE) continue;
        Vec launch = missile_launcher(ship);
        Vec direction = unit(sub(aim,launch));
        *missile = (Missile){launch,mul(direction,790+ship->speed),0,MISSILE_FLYING};
        ship->missiles_used++;
        ship->fire_cooldown = 0.19f;
        return true;
    }
    return false;
}

static void reload_missiles(Ship *ship)
{
    if (!ship->dead && ship->missiles_used > 0 && ship->reload_time <= 0)
        ship->reload_time = reload_seconds;
}

static float missile_hangar_contact(Vec start, Vec direction, float maximum)
{
    Vec center;
    if (!hangar_position(&center)) return INFINITY;
    float nearest = INFINITY;
    for (size_t i = 0; i < sizeof hangar_shell/sizeof hangar_shell[0]; i++) {
        Vec local = sub(start,add(center,hangar_shell[i].center));
        Vec size = hangar_shell[i].half;
        float from[] = {local.x,local.y,local.z};
        float ray[] = {direction.x,direction.y,direction.z};
        float half[] = {size.x+0.58f,size.y+0.58f,size.z+0.58f};
        float enter = 0, leave = fminf(maximum,nearest);
        for (int axis = 0; axis < 3; axis++) {
            if (fabsf(ray[axis]) < 0.00001f) {
                if (fabsf(from[axis]) > half[axis]) enter = INFINITY;
                continue;
            }
            float a = (-half[axis]-from[axis])/ray[axis];
            float b = (half[axis]-from[axis])/ray[axis];
            enter = fmaxf(enter,fminf(a,b));
            leave = fminf(leave,fmaxf(a,b));
        }
        if (enter <= leave) nearest = enter;
    }
    return nearest;
}

static bool missile_contact(Vec start, Vec direction, float distance, float time, Vec *hit)
{
    float nearest = missile_hangar_contact(start,direction,distance);
    for (size_t i = 0; i < body_count; i++) {
        const Body *body = &bodies[i];
        Vec center = sub(body->planet.center,start);
        float along = dot(center,direction);
        float scale = body->type == DERELICT ? 1.35f : body->type == METEORITES ? 1.10f : 1;
        float radius = body->planet.radius*scale+0.58f;
        float cross_section = radius*radius-(dot(center,center)-along*along);
        if (cross_section < 0) continue;
        float half = sqrtf(cross_section);
        float entry = fmaxf(0,along-half);
        float leave = fminf(distance,along+half);
        if (entry > leave || entry >= nearest) continue;
        if (body->type == DERELICT) {
            bool touches = false;
            for (int step = 0; step < 16 && entry <= leave && entry < nearest; step++) {
                Vec sample = add(start,mul(direction,entry));
                float clearance = wreck_distance(body,sample,time);
                if (clearance <= 0.58f) { touches = true; break; }
                entry += fmaxf(0.10f,clearance-0.58f);
            }
            if (!touches) continue;
        }
        nearest = entry;
    }
    if (!isfinite(nearest)) return false;
    *hit = add(start,mul(direction,nearest));
    return true;
}

static int enemy_contact(const Ship *ship, Vec start, Vec direction, float maximum, Vec *hit)
{
    int enemy_index = -1;
    for (int i = 0; i < ENEMY_SLOTS; i++) {
        const Enemy *enemy = &ship->enemies[i];
        if (enemy->remaining <= 0) continue;
        Vec offset = sub(enemy->pos,start);
        float along = dot(offset,direction);
        float radius = red_dimension && !ship->dogfight ? 12 : 7;
        float chord = radius*radius-dot(offset,offset)+along*along;
        if (chord < 0) continue;
        float half = sqrtf(chord);
        float entry = fmaxf(0,along-half);
        if (along+half < 0 || entry >= maximum) continue;
        maximum = entry;
        enemy_index = i;
    }
    if (enemy_index >= 0) *hit = add(start,mul(direction,maximum));
    return enemy_index;
}

static float encounter_random(Ship *ship)
{
    ship->encounter_seed = ship->encounter_seed*1664525u+1013904223u;
    return (ship->encounter_seed >> 8)/16777216.0f;
}

static bool move_enemy(Ship *ship, Enemy *enemy, Vec motion, float time)
{
    Vec relative_start = add(sub(enemy->pos,ship->pos),ship->frame_motion);
    Vec relative_motion = sub(motion,ship->frame_motion);
    float closest = clamp(-dot(relative_start,relative_motion)/
                          fmaxf(dot(relative_motion,relative_motion),0.0001f),0,1);
    Vec gap = add(relative_start,mul(relative_motion,closest));
    float radius = red_dimension && !ship->dogfight ? 16 : 9;
    bool ram = !ship->dead && dot(gap,gap) <= radius*radius;

    // Sample the traveled path so small obstacles cannot slip between frame endpoints.
    int steps = (int)fmaxf(1,ceilf(length(motion)/4));
    for (int step = 0; step <= steps; step++) {
        float fraction = (float)step/steps;
        Vec point = add(enemy->pos,mul(motion,ram ? fminf(fraction,closest) : fraction));
        bool blocked = hangar_distance(point,NULL) < 6;
        for (size_t i = 0; i < body_count && !blocked; i++)
            blocked = body_distance(&bodies[i],point,time) < 8;
        if (ram && fraction >= closest && !blocked) {
            Vec normal = unit(mul(gap,-1));
            if (dot(normal,normal) < 0.1f) normal = mul(orientation(ship).forward,-1);
            ship->pos = sub(ship->pos,mul(ship->frame_motion,1-closest));
            ship->crash_normal = normal;
            ship->crash_velocity = mul(orientation(ship).forward,ship->speed);
            ship->speed = 0;
            ship->dead = true;
        }
        if (blocked || (ram && fraction >= closest)) {
            ship->enemy_blasts[ship->next_enemy_blast++%ENEMY_SLOTS] =
                (EnemyBlast){point,time,true};
            enemy->remaining = 0;
            return false;
        }
    }
    enemy->pos = add(enemy->pos,motion);
    return true;
}

static void advance_enemies(Ship *ship, float dt, float time)
{
    int available = -1;
    for (int i = 0; i < ENEMY_SLOTS; i++) {
        Enemy *enemy = &ship->enemies[i];
        enemy->remaining -= dt;
        if (enemy->remaining <= 0 || length(sub(enemy->pos,ship->pos)) > 1500) {
            enemy->remaining = 0;
            available = i;
            continue;
        }
        Vec drift = {0,9*cosf(time*1.6f+enemy->phase),0};
        if (!move_enemy(ship,enemy,mul(add(enemy->velocity,drift),dt),time)) {
            if (ship->dead) return;
            available = i;
        }
    }
    if (ship->dead || fabsf(ship->speed) < 1.0f) return;
    ship->encounter_timer -= dt;
    if (available < 0 || ship->encounter_timer > 0) return;
    Camera pose = orientation(ship);
    float side = encounter_random(ship) < 0.5f ? -1 : 1;
    float distance = 275+encounter_random(ship)*330;
    float lateral = side*(32+encounter_random(ship)*130);
    float height = (encounter_random(ship)-0.5f)*104;
    Vec spawn = add(ship->pos,add(mul(pose.forward,distance),
                    add(mul(pose.right,lateral),mul(pose.up,height))));
    ship->encounter_timer = 1.15f+encounter_random(ship)*1.95f;
    for (size_t i = 0; i < body_count; i++) {
        if (body_distance(&bodies[i],spawn,time) >= 30) continue;
        ship->encounter_timer = 0.6f;
        return;
    }
    float crossing = 24+encounter_random(ship)*30;
    Vec velocity = add(mul(pose.right,-side*crossing),
                       mul(pose.forward,-28+encounter_random(ship)*57));
    ship->enemies[available] = (Enemy){.pos = spawn, .velocity = velocity, .remaining = 11, .phase = encounter_random(ship)*2*pi};
}

static bool clear_rescue_space(Vec position, float time, float clearance)
{
    for (size_t i = 0; i < body_count; i++)
        if (body_distance(&bodies[i],position,time) < clearance) return false;
    Vec portal;
    return !portal_position(&portal) ||
           length(sub(portal,position)) > portal_radius+clearance;
}

static const float hostile_shot_speed = 800;

static Vec hostile_fire_solution(Vec offset, Vec target_velocity)
{
    float closing = hostile_shot_speed*hostile_shot_speed-dot(target_velocity,target_velocity);
    float along = dot(offset,target_velocity);
    float intercept = (along+sqrtf(along*along+closing*dot(offset,offset)))/closing;
    return unit(add(offset,mul(target_velocity,intercept)));
}

static bool enemy_route_clear(Vec position, Vec direction, float lookahead, float time)
{
    for (int step = 1; step <= 2; step++) {
        Vec point = add(position,mul(direction,lookahead*step*0.5f));
        if (hangar_distance(point,NULL) < 22 || !clear_rescue_space(point,time,25))
            return false;
    }
    return true;
}

static Vec avoidance_course(Vec position, float lookahead, Vec heading, Vec goal, float time)
{
    if (enemy_route_clear(position,heading,lookahead,time) &&
        enemy_route_clear(position,goal,lookahead,time)) return goal;
    Vec up = fabsf(heading.y) < 0.85f ? (Vec){0,1,0} : (Vec){0,0,1};
    Vec right = unit(cross(up,heading));
    up = cross(heading,right);
    Vec escape[] = {right,mul(right,-1),up,mul(up,-1),mul(heading,-1)};
    Vec best = escape[4];
    float score = -2;
    for (size_t i = 0; i < sizeof escape/sizeof escape[0]; i++) {
        Vec course = unit(add(escape[i],mul(heading,0.25f)));
        float alignment = dot(course,goal);
        if (alignment <= score || !enemy_route_clear(position,course,lookahead,time)) continue;
        score = alignment;
        best = course;
    }
    return best;
}

static Enemy *autopilot_enemy(Ship *ship)
{
    Enemy *target = NULL;
    float nearest = INFINITY;
    for (int i = 0; i < DOGFIGHT_ENEMY_LIMIT; i++) {
        Enemy *enemy = &ship->enemies[i];
        if (enemy->remaining <= 0) continue;
        Vec offset = sub(enemy->pos,ship->pos);
        float distance = dot(offset,offset);
        if (distance >= nearest) continue;
        target = enemy;
        nearest = distance;
    }
    return target;
}

static bool autopilot_shot(const Ship *ship, const Enemy *target, float time, Vec *aim)
{
    Vec launch = missile_launcher(ship);
    Vec offset = sub(target->pos,launch);
    float distance = length(offset);
    if (target->pursuit_time < 0.72f || ship->speed < 75 || distance > 185 || distance < 35 ||
        dot(orientation(ship).forward,unit(offset)) < 0.94f) return false;
    Vec obstruction;
    if (missile_contact(launch,unit(offset),distance,time,&obstruction)) return false;
    Vec intercept = add(offset,mul(target->velocity,distance/(790+ship->speed)));
    if (missile_contact(launch,unit(intercept),length(intercept),time,&obstruction)) return false;
    *aim = add(launch,intercept);
    return true;
}

static bool advance_dogfight(Ship *ship, float dt, float time)
{
    bool hit = false;
    ship->hit_flash = fmaxf(0,ship->hit_flash-dt);
    for (int i = 0; i < HOSTILE_SHOT_SLOTS; i++) {
        HostileShot *shot = &ship->hostile_shots[i];
        if (shot->remaining <= 0) continue;
        float step = fminf(dt,shot->remaining);
        float speed = length(shot->velocity);
        Vec obstacle;
        bool blocked = speed*step > 0 &&
            missile_contact(shot->pos,mul(shot->velocity,1/speed),speed*step,time,&obstacle);
        if (blocked) step = length(sub(obstacle,shot->pos))/speed;
        Vec shot_motion = mul(shot->velocity,step);
        Vec start = add(sub(shot->pos,ship->pos),ship->frame_motion);
        Vec player_motion = dt > 0 ? mul(ship->frame_motion,step/dt) : (Vec){0};
        Vec sweep = sub(shot_motion,player_motion);
        float closest = clamp(-dot(start,sweep)/fmaxf(dot(sweep,sweep),0.0001f),0,1);
        Vec gap = add(start,mul(sweep,closest));
        if (!ship->dead && dot(gap,gap) <= 5.2f*5.2f) {
            shot->remaining = 0;
            ship->hit_flash = 0.42f;
            hit = true;
        } else if (blocked) {
            shot->remaining = 0;
        } else {
            shot->remaining -= dt;
            shot->pos = add(shot->pos,shot_motion);
        }
    }
    if (ship->dead) return false;

    Camera player = orientation(ship);
    float player_speed = fabsf(ship->speed);
    const float minimum_pursuit_speed = 105;
    float speed_limit = fmaxf(player_speed,minimum_pursuit_speed);
    float close_attack = 1-clamp(player_speed/75,0,1);
    float firing_range = approach(560,185,close_attack);
    Vec player_velocity = dt > 0 ? mul(ship->frame_motion,1/dt) : (Vec){0};
    int available = -1;
    for (int i = 0; i < DOGFIGHT_ENEMY_LIMIT; i++) {
        Enemy *enemy = &ship->enemies[i];
        Vec offset = sub(ship->pos,enemy->pos);
        float distance = length(offset);
        if (enemy->remaining <= 0 || distance > 1800) {
            enemy->remaining = 0;
            available = i;
            continue;
        }
        Vec heading = enemy->heading;
        if (dot(heading,heading) < 0.1f) heading = unit(enemy->velocity);
        if (dot(heading,heading) < 0.1f) heading = unit(offset);
        Vec aim = hostile_fire_solution(offset,player_velocity);
        Vec closing = sub(enemy->velocity,player_velocity);
        float time_to_pass = dot(offset,closing)/fmaxf(dot(closing,closing),1);
        Vec pass_gap = sub(offset,mul(closing,time_to_pass));
        bool collision_course = time_to_pass >= 0 && time_to_pass < 0.28f &&
                                dot(pass_gap,pass_gap) < 22*22;
        enemy->break_time = fmaxf(0,enemy->break_time-dt);
        if (collision_course || (enemy->break_time == 0 && distance < 52)) {
            Vec lateral = sub(pass_gap,mul(heading,dot(pass_gap,heading)));
            if (dot(lateral,lateral) > 4) {
                lateral = unit(mul(lateral,-1));
            } else {
                lateral = unit(cross(player.up,heading));
                if (dot(lateral,lateral) < 0.1f) lateral = player.right;
                if (sinf(enemy->phase) < 0) lateral = mul(lateral,-1);
            }
            enemy->break_direction = unit(add(mul(heading,0.35f),lateral));
            enemy->break_time = 0.75f+0.20f*fabsf(sinf(enemy->phase));
        }
        Vec goal = enemy->break_time > 0 ? enemy->break_direction : aim;
        if (enemy->break_time == 0 && distance > firing_range+15 && distance < 380) {
            Vec side = unit(cross(player.up,aim));
            float weave = sinf(time*4.4f+enemy->phase);
            goal = unit(add(goal,add(mul(side,weave*0.36f*close_attack),
                                    mul(player.up,0.15f*close_attack*cosf(time*3+enemy->phase)))));
        }
        // A predicted collision with the player takes priority over terrain routing.
        if (!collision_course) goal = avoidance_course(enemy->pos,45+length(enemy->velocity)*0.45f,heading,goal,time);
        Vec turn = sub(goal,mul(heading,dot(heading,goal)));
        if (dot(turn,turn) < 0.0001f) {
            Vec axis = fabsf(heading.y) < 0.85f ? (Vec){0,1,0} : (Vec){0,0,1};
            turn = cross(axis,heading);
        }
        float turn_rate = collision_course ? 4.3f : 2.35f;
        float angle = fminf(acosf(clamp(dot(heading,goal),-1,1)),turn_rate*dt);
        Vec wing_axis = unit(cross(player.up,heading));
        enemy->bank = approach(enemy->bank,-0.75f*dot(unit(turn),wing_axis)*
                               clamp(angle/fmaxf(dt,0.0001f),0,1),1-expf(-5*dt));
        heading = unit(add(mul(heading,cosf(angle)),mul(unit(turn),sinf(angle))));
        float cruise = 0.72f+0.12f*sinf(enemy->phase);
        float pace = approach(cruise,0.98f,clamp((distance-140)/380,0,1));
        if (enemy->break_time > 0) pace *= 0.75f;
        if (collision_course) pace = fminf(pace,0.48f);
        float speed = approach(length(enemy->velocity),speed_limit*pace,
                               1-expf(-(collision_course ? 4.5f : 1.9f)*dt));
        enemy->heading = heading;
        enemy->velocity = mul(heading,fminf(speed,speed_limit));
        if (!move_enemy(ship,enemy,mul(enemy->velocity,dt),time)) {
            if (ship->dead) return hit;
            available = i;
            continue;
        }
        enemy->cooldown -= dt;
        aim = hostile_fire_solution(sub(ship->pos,enemy->pos),player_velocity);
        if (enemy->break_time > 0 || enemy->cooldown > 0 || distance > firing_range ||
            dot(heading,aim) < 0.985f) continue;
        Vec muzzle = add(enemy->pos,mul(heading,6.6f));
        Vec obstruction;
        if (missile_contact(muzzle,aim,distance,time,&obstruction)) continue;
        for (int j = 0; j < HOSTILE_SHOT_SLOTS; j++) {
            if (ship->hostile_shots[j].remaining > 0) continue;
            ship->hostile_shots[j] = (HostileShot){muzzle,mul(aim,hostile_shot_speed),0.8f};
            enemy->cooldown = 0.55f+encounter_random(ship)*0.4f;
            break;
        }
    }

    ship->encounter_timer -= dt;
    if (available < 0 || ship->encounter_timer > 0) return hit;
    float side = encounter_random(ship) < 0.5f ? -1 : 1;
    Vec spawn = model_point(player,(Vec){side*(65+encounter_random(ship)*125),
        (encounter_random(ship)-0.25f)*170,370+encounter_random(ship)*160});
    ship->encounter_timer = 0.45f;
    if (!clear_rescue_space(spawn,time,35) || hangar_distance(spawn,NULL) < 20) return hit;
    Vec heading = unit(sub(ship->pos,spawn));
    ship->enemies[available] = (Enemy){.pos = spawn, .heading = heading,
        .velocity = mul(heading,speed_limit*0.76f), .remaining = 1,
        .phase = encounter_random(ship)*2*pi, .cooldown = 0.6f};
    ship->encounter_timer = 2.2f+encounter_random(ship)*1.3f;
    return hit;
}

static bool advance_astronauts(Ship *ship, float dt, float time)
{
    if (ship->dead || ship->transit > 0) return false;
    bool rescued = false;
    int available = -1;
    for (int i = 0; i < ASTRONAUT_SLOTS; i++) {
        Astronaut *astronaut = &ship->astronauts[i];
        astronaut->remaining -= dt;
        if (astronaut->remaining > 0) {
            astronaut->pos = add(astronaut->pos,mul(astronaut->velocity,dt));
            float distance = length(sub(astronaut->pos,ship->pos));
            bool reachable = distance <= 1200 && clear_rescue_space(astronaut->pos,time,3);
            if (reachable && distance <= 22) {
                ship->rescued++;
                rescued = true;
                astronaut->remaining = 0;
            } else if (!reachable) {
                astronaut->remaining = 0;
            }
        }
        if (astronaut->remaining <= 0) available = i;
    }
    if (fabsf(ship->speed) < 1.0f) return rescued;
    ship->rescue_timer -= dt;
    if (available < 0 || ship->rescue_timer > 0) return rescued;
    Camera pose = orientation(ship);
    float distance = 160+encounter_random(ship)*145;
    float side = (encounter_random(ship)-0.5f)*115;
    float height = (encounter_random(ship)-0.5f)*60;
    Vec position = add(ship->pos,add(mul(pose.forward,distance),
                       add(mul(pose.right,side),mul(pose.up,height))));
    ship->rescue_timer = 2.8f+encounter_random(ship)*3.1f;
    if (clear_rescue_space(position,time,36)) {
        Vec drift = mul(pose.right,(encounter_random(ship)-0.5f)*5);
        ship->astronauts[available] = (Astronaut){position,drift,19,
                                                 encounter_random(ship)*2*pi};
    } else ship->rescue_timer = 0.7f;
    return rescued;
}

static bool advance_missiles(Ship *ship, float dt, float time, Vec aim)
{
    ship->fire_cooldown = fmaxf(0,ship->fire_cooldown-dt);
    if (ship->reload_time > 0) {
        ship->reload_time = fmaxf(0,ship->reload_time-dt);
        if (ship->reload_time == 0) ship->missiles_used = 0;
    }
    bool impact = false;
    for (int i = 0; i < MISSILE_SLOTS; i++) {
        Missile *missile = &ship->missiles[i];
        if (missile->state == MISSILE_FREE) continue;
        missile->age += dt;
        if (missile->state == MISSILE_IMPACT) {
            if (missile->age >= 0.65f) missile->state = MISSILE_FREE;
            continue;
        }
        if (missile->age >= 4.0f) {
            missile->state = MISSILE_FREE;
            continue;
        }
        Vec direction = unit(missile->velocity);
        float speed = length(missile->velocity);
        Vec course = unit(sub(aim,missile->pos));
        if (dot(direction,course) > 0) {
            float turn = 1-expf(-3.8f*dt);
            direction = unit(add(mul(direction,1-turn),mul(course,turn)));
        }
        float distance = speed*dt;
        missile->velocity = mul(direction,speed);
        Vec hit;
        bool hit_body = distance > 0 && missile_contact(missile->pos,direction,distance,time,&hit);
        float limit = hit_body ? length(sub(hit,missile->pos)) : distance;
        int enemy = enemy_contact(ship,missile->pos,direction,limit,&hit);
        if (enemy >= 0) {
            ship->enemies[enemy].remaining = 0;
            ship->shutdowns++;
        }
        if (hit_body || enemy >= 0) {
            missile->state = MISSILE_IMPACT;
            missile->age = 0;
            missile->pos = hit;
            impact = true;
        } else {
            missile->pos = add(missile->pos,mul(missile->velocity,dt));
        }
    }
    return impact;
}

static void record_speed(Ship *ship, float dt)
{
    const float interval = 0.20f;
    ship->sample_clock += dt;
    while (ship->sample_clock >= interval) {
        ship->sample_clock -= interval;
        ship->speed_history[ship->next_sample] = ship->speed;
        ship->next_sample = (ship->next_sample+1)%SPEED_SAMPLES;
    }
}

static void advance_transit(Ship *ship, float dt, float time)
{
    float previous = ship->transit;
    ship->transit += dt;
    if (previous < transit_duration*0.5f && ship->transit >= transit_duration*0.5f) {
        set_dimension(!red_dimension);
        origin = (ChunkCoord){0};
        Vec forward = orientation(ship).forward;
        ship->pos = add(portal_home,mul(forward,210));
        rebase(&ship->pos);
        stream_chunks();
        update_bodies(time);
        memset(ship->missiles,0,sizeof ship->missiles);
        memset(ship->enemies,0,sizeof ship->enemies);
        memset(ship->enemy_blasts,0,sizeof ship->enemy_blasts);
        memset(ship->hostile_shots,0,sizeof ship->hostile_shots);
        ship->hit_flash = 0;
        memset(ship->astronauts,0,sizeof ship->astronauts);
        ship->encounter_timer = 4;
        ship->rescue_timer = 2;
        ship->speed = fmaxf(72,ship->speed);
        ship->yaw_rate = ship->pitch_rate = ship->roll_rate = ship->yaw_thrust = 0;
        ship->pitch_lag = ship->pitch_thrust = ship->elevator = 0;
    }
    if (ship->transit >= transit_duration) ship->transit = 0;
}

static float angular_step(float *rate, float target, float acceleration,
                          float braking, float dt)
{
    float previous = *rate;
    float limit = target*previous < 0 || fabsf(target) < fabsf(previous)
        ? braking : acceleration;
    float change = target-previous;
    float ramp_time = fminf(dt,fabsf(change)/limit);
    *rate = ramp_time < dt ? target : previous+copysignf(limit*ramp_time,change);
    return 0.5f*(previous+*rate)*ramp_time+target*(dt-ramp_time);
}

static void fly(Ship *ship, float steer, float climb, float roll, int throttle, bool boost,
                bool brake, float dt, float time)
{
    ship->frame_motion = (Vec){0};
    if (ship->transit > 0) {
        advance_transit(ship,dt,time);
        return;
    }
    if (ship->dead) {
        update_bodies(time);
        ship->crash_time = fminf(4.0f,ship->crash_time+dt);
        return;
    }
    ship->yaw_commanded = steer != 0;
    float target_yaw_rate = steer*max_yaw_rate;
    ship->yaw_thrust = clamp((target_yaw_rate-ship->yaw_rate)/max_yaw_rate,-1,1);
    float yaw_angle = angular_step(&ship->yaw_rate,target_yaw_rate,4.5f,6.5f,dt);
    float roll_angle = angular_step(&ship->roll_rate,roll*max_roll_rate,7.5f,9.5f,dt);
    ship->pitch_commanded = climb != 0;
    float target_pitch_rate = climb*max_pitch_rate;
    ship->pitch_thrust = clamp((target_pitch_rate-ship->pitch_rate)/max_pitch_rate,-1,1);
    float pitch_angle = angular_step(&ship->pitch_rate,target_pitch_rate,4.0f,5.5f,dt);
    ship->elevator = approach(ship->elevator,climb*0.42f,1-expf(-12*dt));
    if (yaw_angle || pitch_angle || roll_angle)
        turn_ship(ship,yaw_angle,pitch_angle,roll_angle);
    ship->aileron = approach(ship->aileron,roll*0.49f,1-expf(-8*dt));
    float cap = boost ? 310.0f : 125.0f;
    if (brake) ship->speed = copysignf(fmaxf(0,fabsf(ship->speed)-225*dt),ship->speed);
    else if (throttle < 0) ship->speed = fmaxf(-37, ship->speed-75*dt);
    else if (ship->speed > cap) ship->speed = fmaxf(cap,ship->speed-62*dt);
    else if (throttle > 0) ship->speed = fminf(cap, ship->speed+(boost ? boost_acceleration : 72)*dt);
    // Carry a little momentum through pitch changes without delaying yaw or throttle.
    float lag_weight = clamp(fabsf(ship->speed)/125,0,1);
    float catchup = -expm1f(-9*dt);
    float lag_target = dt > 0 ? pitch_angle*lag_weight/(9*dt) : 0;
    ship->pitch_lag = approach(ship->pitch_lag,lag_target,catchup);
    Camera pose = orientation(ship);
    Vec direction = sub(mul(pose.forward,cosf(ship->pitch_lag)),
                        mul(pose.up,sinf(ship->pitch_lag)));
    Vec velocity = mul(direction,ship->speed);
    ship->frame_motion = mul(velocity,dt);
    Vec next = add(ship->pos,ship->frame_motion);
    Vec old_position = next;
    rebase(&next);
    Vec shift = sub(next,old_position);
    if (dot(shift,shift) > 0) {
        for (int i = 0; i < MISSILE_SLOTS; i++)
            if (ship->missiles[i].state != MISSILE_FREE)
                ship->missiles[i].pos = add(ship->missiles[i].pos,shift);
        for (int i = 0; i < ENEMY_SLOTS; i++)
            if (ship->enemies[i].remaining > 0)
                ship->enemies[i].pos = add(ship->enemies[i].pos,shift);
        for (int i = 0; i < ENEMY_SLOTS; i++)
            if (ship->enemy_blasts[i].active)
                ship->enemy_blasts[i].pos = add(ship->enemy_blasts[i].pos,shift);
        for (int i = 0; i < HOSTILE_SHOT_SLOTS; i++)
            if (ship->hostile_shots[i].remaining > 0)
                ship->hostile_shots[i].pos = add(ship->hostile_shots[i].pos,shift);
        for (int i = 0; i < ASTRONAUT_SLOTS; i++)
            if (ship->astronauts[i].remaining > 0)
                ship->astronauts[i].pos = add(ship->astronauts[i].pos,shift);
    }
    update_bodies(time);
    Vec portal;
    if (portal_position(&portal) && length(sub(next,portal)) < portal_radius) {
        ship->pos = next;
        ship->transit = 0.001f;
        return;
    }
    Vec wall_normal;
    if (hangar_distance(next,&wall_normal) < 5) {
        ship->crash_velocity = velocity;
        ship->crash_normal = wall_normal;
        ship->pos = next;
        ship->speed = 0;
        ship->dead = true;
        return;
    }
    for (size_t i = 0; i < body_count; i++) {
        const Body *body = &bodies[i];
        if (body_distance(body,next,time) >= 8) continue;
        ship->crash_velocity = velocity;
        ship->crash_normal = unit(sub(next,body->planet.center));
        if (dot(ship->crash_normal,ship->crash_normal) < 0.1f)
            ship->crash_normal = mul(orientation(ship).forward,-1);
        if (body->type != DERELICT) {
            Vec center = body->planet.center;
            Vec radial = sub(next,center);
            next = add(center,mul(unit(radial),surface_radius(body)+8));
        }
        ship->speed = 0;
        ship->dead = true;
        break;
    }
    ship->pos = next;
    record_speed(ship,dt);
}

static bool visor_active;
static int visor_lift[MENU_WIDTH], visor_inset[MENU_HEIGHT];

static int visor_pixel(int x, int y)
{
    // Bend the HUD in two discrete shears so small bitmap glyphs keep every pixel.
    y -= visor_lift[x];
    int inset = visor_inset[y];
    x += x < WIDTH/2 ? inset : -inset;
    return y*WIDTH+x;
}

static void prepare_visor(void)
{
    static int visor_width, visor_height;
    if (WIDTH == visor_width && HEIGHT == visor_height) return;
    visor_width = WIDTH;
    visor_height = HEIGHT;
    for (int x = 0; x < WIDTH; x++) {
        float edge = 2.0f*x/WIDTH-1;
        visor_lift[x] = (int)lroundf(HEIGHT*0.032f*edge*edge);
    }
    for (int y = 0; y < HEIGHT; y++) {
        float edge = 2.0f*y/HEIGHT-1;
        visor_inset[y] = (int)lroundf(HEIGHT*0.018f*edge*edge);
    }
}

static void rect(int x, int y, int w, int h, uint32_t color)
{
    for (int j = y; j < y+h; j++)
        for (int i = x; i < x+w; i++)
            pixels[visor_active ? visor_pixel(i,j) : j*WIDTH+i] = color;
}

static void draw_explosion(Camera cam, Vec center, float age)
{
    if (age >= 1.65f) return;
    const uint32_t hot[] = {0xffe66e35, 0xffffb75b, 0xffffe0a1, 0xffc24829};
    for (int i = 0; i < 38; i++) {
        float azimuth = i*2.399963f;
        float height = 1.0f-2.0f*(i+0.5f)/38;
        float ring = sqrtf(1-height*height);
        Vec direction = {cosf(azimuth)*ring,height,sinf(azimuth)*ring};
        Vec chunk = add(center,mul(direction,age*(4.5f+(i*7)%12)));
        float size = (0.25f+0.11f*(i%5))*(1-age/1.65f);
        float spin = azimuth+age*(3+i%6);
        Vec a = add(mul(cam.right,cosf(spin)*size),mul(cam.up,sinf(spin)*size));
        Vec b = add(mul(cam.right,-sinf(spin)*size),mul(cam.up,cosf(spin)*size));
        uint32_t color = age < 0.62f ? hot[i%4] : shade(0xb26648,1-age/2);
        triangle(cam,add(chunk,a),add(chunk,b),sub(chunk,mul(a,0.65f)),color);
    }
}

static void draw_crash_flash(Camera cam, Vec position, float age, float energy)
{
    if (age >= 0.44f) return;
    Vec view = camera_point(cam,position);
    if (view.z <= near_plane) return;
    Screen screen = project(view);
    float radius = clamp(focal*(4+age*38)*energy*screen.inv_z,1,125);
    int left = (int)clamp(floorf(screen.x-radius),0,WIDTH-1);
    int right = (int)clamp(ceilf(screen.x+radius),0,WIDTH-1);
    int top = (int)clamp(floorf(screen.y-radius),0,HEIGHT-1);
    int bottom = (int)clamp(ceilf(screen.y+radius),0,HEIGHT-1);
    float fade = 1-smoothstep(age/0.44f);
    for (int y = top; y <= bottom; y++) {
        float dy = (y+0.5f-screen.y)/radius;
        for (int x = left; x <= right; x++) {
            int index = y*WIDTH+x;
            if (depth[index] > screen.inv_z*1.03f) continue;
            float dx = (x+0.5f-screen.x)/radius;
            float glow = fmaxf(0,1-dx*dx-dy*dy);
            float intensity = glow*glow*fade;
            uint32_t color = mix_color(0xe35420,0xffefd0,glow*glow);
            pixels[index] = mix_color(pixels[index],color,intensity);
        }
    }
}

static void draw_ship_crash(Camera cam, const Ship *ship)
{
    float age = ship->crash_time;
    if (age >= 3.2f) return;
    Vec normal = ship->crash_normal;
    Vec tangential = sub(ship->crash_velocity,mul(normal,dot(ship->crash_velocity,normal)));
    Vec drift = mul(tangential,0.12f);
    float energy = 0.78f+clamp(length(ship->crash_velocity)/310,0,1)*0.45f;
    Vec center = add(ship->pos,mul(normal,-3));
    draw_crash_flash(cam,center,age,energy);
    for (unsigned i = 0; i < 80; i++) {
        uint64_t key = i*UINT64_C(64913)+307;
        float life = i < 22 ? 1.65f+1.4f*fraction(key) : 0.25f+1.05f*fraction(key);
        if (age > life) continue;
        float angle = fraction(key+1)*2*pi, y = 2*fraction(key+2)-1;
        float horizon = sqrtf(1-y*y);
        Vec direction = {cosf(angle)*horizon,y,sinf(angle)*horizon};
        float inward = dot(direction,normal);
        if (inward < 0) direction = sub(direction,mul(normal,2*inward));
        Vec velocity = add(drift,mul(direction,energy*(9+fraction(key+3)*(i < 22 ? 31 : 95))));
        Vec start = add(center,mul(direction,1.3f+2.2f*fraction(key+4)));
        Vec pos = add(start,mul(velocity,age));
        if (i < 22) {
            float spin = angle+age*(4+fraction(key+5)*8);
            float size = (0.32f+1.25f*fraction(key+6))*
                         (1-smoothstep((age/life-0.7f)/0.3f));
            Vec a = mul((Vec){cosf(spin),sinf(spin),0.38f},size);
            Vec b = mul((Vec){-0.4f*sinf(spin),0.4f*cosf(spin),0.74f},size);
            Vec tip = add(pos,mul(unit(cross(a,b)),size*0.52f));
            uint32_t metal = i%3 == 0 ? 0x784c4c : 0x526479;
            ship_face(cam,add(pos,a),add(pos,b),tip,metal);
            ship_face(cam,add(pos,b),sub(pos,a),tip,shade(metal,0.71f));
            ship_face(cam,sub(pos,a),sub(pos,b),tip,metal);
            ship_face(cam,sub(pos,b),add(pos,a),tip,shade(metal,0.87f));
        } else {
            float fade = 1-age/life;
            Vec tail = add(start,mul(velocity,fmaxf(0,age-0.052f)));
            Vec side = mul(cam.right,0.07f+fade*0.15f);
            uint32_t tint = mix_color(0x9b3320,0xffdb9c,fade);
            triangle(cam,sub(pos,side),add(pos,side),tail,tint);
        }
    }
}

static void draw_ufo(Camera cam, Camera pose, float phase)
{
    const float radii[] = {0,3.8f,6.1f,10.9f,10.6f,6.2f,3.2f,0};
    const float heights[] = {5.4f,4.6f,1.8f,0.42f,-0.69f,-2.05f,-2.65f,-2.65f};
    const uint32_t metal[] = {0x8ed9be,0x569b91,0x9ca7a9,0x48576a,
                              0x798795,0x3e516b,0x387d7c};
    for (int i = 0; i < 20; i++) {
        float a = i*pi/10+phase, b = a+pi/10;
        Vec first = {cosf(a),0,sinf(a)}, second = {cosf(b),0,sinf(b)};
        for (int band = 0; band < 7; band++) {
            Vec lower = {0,heights[band],0}, upper = {0,heights[band+1],0};
            aircraft_quad(cam,pose,add(lower,mul(first,radii[band])),
                add(lower,mul(second,radii[band])),
                add(upper,mul(second,radii[band+1])),
                add(upper,mul(first,radii[band+1])),metal[band]);
        }
        float c = a+pi/85, d = b-pi/85;
        Vec light_a = {cosf(c)*10.92f,0.19f,sinf(c)*10.92f};
        Vec light_b = {cosf(d)*10.92f,0.19f,sinf(d)*10.92f};
        aircraft_emissive(cam,pose,light_a,light_b,add(light_b,(Vec){0,-0.48f,0}),
                          add(light_a,(Vec){0,-0.48f,0}),
                          i%4 == 0 ? 0xffe6f4a8 : 0xff49c9a8);
    }
}

static void draw_enemy_fighter(Camera cam, Camera pose)
{
    static const float z[] = {-2.15f,-1.55f,-0.10f,1.35f,1.92f,2.24f};
    static const float radius[] = {0,1.35f,1.78f,1.48f,1.01f,0};
    for (int ring = 0; ring < 5; ring++) {
        Vec rear = {0,0,z[ring]}, front = {0,0,z[ring+1]};
        for (int i = 0; i < 10; i++) {
            float a = i*pi/5, b = (i+1)*pi/5;
            float r0 = radius[ring], r1 = radius[ring+1];
            uint32_t color = ring == 4 ? (i%2 ? 0x294653 : 0x3c5960) : 0x8c8587;
            aircraft_quad(cam,pose,aircraft_ring(rear,r0,r0,a),aircraft_ring(rear,r0,r0,b),
                          aircraft_ring(front,r1,r1,b),aircraft_ring(front,r1,r1,a),color);
        }
    }

    for (int side = -1; side <= 1; side += 2) {
        const Vec spar[] = {{1.1f*side,0,0.50f},{4.0f*side,0.05f,-0.44f},
                            {4.0f*side,-0.03f,-1.19f},{1.15f*side,0,-0.39f}};
        aircraft_panel(cam,pose,spar,(Vec){0,0.21f,0},0x736d76);
        Vec center = {side*4.05f,0,-0.80f};
        const Vec rim[] = {{side*4.36f,4.52f,-1.8f},{side*4.20f,3.54f,1.61f},
                           {side*3.96f,-3.76f,2.08f},{side*4.17f,-4.63f,-1.25f},
                           {side*4.32f,-2.62f,-3.32f}};
        for (int i = 0; i < 5; i++) {
            Vec a = rim[i], b = rim[(i+1)%5];
            const Vec panel[] = {center,a,b,center};
            aircraft_panel(cam,pose,panel,(Vec){0.070f,0,0},i%2 ? 0x413341 : 0x332c3d);
            for (int face = -1; face <= 1; face += 2) {
                Vec offset = {0.081f*face,0,0};
                Vec outer_a = add(a,offset), outer_b = add(b,offset);
                Vec inner_a = add(outer_a,mul(sub(center,a),0.105f));
                Vec inner_b = add(outer_b,mul(sub(center,b),0.105f));
                aircraft_quad(cam,pose,outer_a,outer_b,inner_b,inner_a,0x897681);
            }
        }
        Vec tail = {side*0.68f,0,-1.84f};
        aircraft_emissive(cam,pose,add(tail,(Vec){-0.18f,0.12f,0}),
            add(tail,(Vec){0.18f,0.12f,0}),add(tail,(Vec){0.09f,-0.16f,0}),
            add(tail,(Vec){-0.09f,-0.16f,0}),0xffff754d);
    }
}

static void draw_enemies(Camera cam, const Ship *ship, float time)
{
    for (int i = 0; i < ENEMY_SLOTS; i++) {
        const Enemy *enemy = &ship->enemies[i];
        if (enemy->remaining <= 0) continue;
        Vec view = camera_point(cam,enemy->pos);
        if (!world_visible(view,14)) continue;
        Vec forward = ship->dogfight && dot(enemy->heading,enemy->heading) > 0.1f
            ? enemy->heading : unit(enemy->velocity);
        Vec vertical = fabsf(forward.y) > 0.98f ? (Vec){0,0,1} : (Vec){0,1,0};
        Vec right = unit(cross(vertical,forward));
        Camera pose = {enemy->pos,right,cross(forward,right),forward};
        if (ship->dogfight) {
            hostile_livery = true;
            draw_spacefighter(cam,pose,enemy->bank,0.75f,time);
            hostile_livery = false;
        } else if (red_dimension) {
            float tilt = 0.21f*sinf(time*1.65f+enemy->phase);
            pose.right = add(mul(right,cosf(tilt)),mul(pose.up,sinf(tilt)));
            pose.up = cross(forward,pose.right);
            draw_ufo(cam,pose,time*0.68f+enemy->phase);
        } else {
            draw_enemy_fighter(cam,pose);
        }
        if (view.z < 24 || view.z > 1000) continue;
        Screen mark = project(view);
        int x = (int)mark.x, y = (int)mark.y;
        int radius = (int)clamp(11+focal*9/view.z,12,25);
        if (x-radius < 0 || x+radius >= WIDTH || y-radius < 0 || y+radius >= HEIGHT)
            continue;
        if (depth[y*WIDTH+x] > 1/(view.z-14)) continue;
        uint32_t color = shade(ship->dogfight ? 0xff9f65 : 0xbd6559,0.85f+0.12f*sinf(time*4+enemy->phase));
        rect(x-radius,y-radius,4,1,color);
        rect(x-radius,y-radius,1,4,color);
        rect(x+radius-3,y+radius,4,1,color);
        rect(x+radius,y+radius-3,1,4,color);
    }
}

static void draw_hostile_shots(Camera cam, const Ship *ship)
{
    for (int i = 0; i < HOSTILE_SHOT_SLOTS; i++) {
        const HostileShot *shot = &ship->hostile_shots[i];
        if (shot->remaining <= 0) continue;
        Vec tail = sub(shot->pos,mul(shot->velocity,0.019f));
        Vec edge = mul(unit(cross(shot->velocity,sub(cam.eye,shot->pos))),0.45f);
        triangle(cam,add(tail,edge),sub(tail,edge),shot->pos,0xffff6535);
        triangle(cam,add(shot->pos,edge),sub(shot->pos,edge),tail,0xffffb274);
    }
}

static Vec suit_vertex(Vec center, Vec radii, float latitude, float longitude)
{
    float ring = sinf(latitude);
    return add(center,(Vec){radii.x*ring*cosf(longitude),radii.y*cosf(latitude),
                            radii.z*ring*sinf(longitude)});
}

static void suit_shape(Camera cam, Camera pose, Vec center, Vec radii, uint32_t color,
                       bool helmet)
{
    int rings = helmet ? 8 : 5, sides = helmet ? 16 : 10;
    for (int row = 0; row < rings; row++) {
        float p = row*pi/rings, q = (row+1)*pi/rings;
        for (int col = 0; col < sides; col++) {
            float a = col*2*pi/sides, b = (col+1)*2*pi/sides;
            uint32_t surface = color;
            if (helmet && row >= 2 && row <= 5 && col >= 1 && col <= 6) {
                float reflect = 0.21f+0.69f*sinf((col+0.5f)*pi/8)*(1-(row-2)*0.20f);
                surface = mix_color(0x334555,0xb0a170,reflect);
            }
            aircraft_quad(cam,pose,suit_vertex(center,radii,p,a),suit_vertex(center,radii,p,b),
                          suit_vertex(center,radii,q,b),suit_vertex(center,radii,q,a),surface);
        }
    }
}

static void suit_limb(Camera cam, Camera pose, Vec start, Vec end, float width, uint32_t color)
{
    Vec delta = sub(end,start);
    Vec axis = unit(delta);
    Vec across = unit(cross(axis,(Vec){0,0,1}));
    Vec normal = cross(across,axis);
    Camera limb = {model_point(pose,mul(add(start,end),0.5f)),
        sub(model_point(pose,across),pose.eye),sub(model_point(pose,axis),pose.eye),
        sub(model_point(pose,normal),pose.eye)};
    suit_shape(cam,limb,(Vec){0,0,0},
               (Vec){width,length(delta)*0.60f,width*0.88f},color,false);
}

static void draw_suit(Camera cam, Camera pose, float spin)
{
    const uint32_t fabric = 0xdcd8c9, rubber = 0x798486, stripe = 0xb5704f;
    suit_shape(cam,pose,(Vec){0,0.34f,0},(Vec){0.90f,1.05f,0.59f},fabric,false);
    suit_shape(cam,pose,(Vec){0,-0.65f,0},(Vec){0.70f,0.48f,0.51f},0xbfc3bc,false);
    suit_shape(cam,pose,(Vec){0,1.23f,0.02f},(Vec){0.63f,0.24f,0.59f},0x9ca6a4,false);
    suit_shape(cam,pose,(Vec){0,1.77f,0.09f},(Vec){0.66f,0.63f,0.65f},0xe5e2d4,true);
    wreck_box(cam,pose,(Vec){0,0.40f,-0.71f},(Vec){0.68f,0.80f,0.30f},0x949c9a);
    wreck_box(cam,pose,(Vec){0,0.25f,0.56f},(Vec){0.31f,0.32f,0.08f},0x878e90);
    aircraft_emissive(cam,pose,(Vec){-0.18f,0.46f,0.646f},(Vec){0.13f,0.46f,0.646f},
        (Vec){0.13f,0.36f,0.646f},(Vec){-0.18f,0.36f,0.646f},0xff74cbb9);
    for (int side = -1; side <= 1; side += 2) {
        float drift = 0.15f*sinf(spin*1.22f+side);
        Vec shoulder = {0.72f*side,0.86f,0};
        Vec elbow = {(1.22f+drift)*side,0.17f,0.10f};
        Vec wrist = {(1.43f+drift)*side,-0.29f,0.54f+side*0.13f};
        Vec hip = {0.39f*side,-0.65f,0};
        Vec knee = {(0.57f+drift)*side,-1.47f,0.22f};
        Vec ankle = {(0.66f+drift)*side,-2.27f,-0.02f+side*0.19f};
        suit_limb(cam,pose,shoulder,elbow,0.30f,fabric);
        suit_limb(cam,pose,elbow,wrist,0.25f,fabric);
        suit_shape(cam,pose,elbow,(Vec){0.25f,0.19f,0.23f},rubber,false);
        suit_shape(cam,pose,wrist,(Vec){0.22f,0.23f,0.23f},0xc5c9c1,false);
        suit_limb(cam,pose,hip,knee,0.36f,fabric);
        suit_limb(cam,pose,knee,ankle,0.28f,fabric);
        suit_shape(cam,pose,knee,(Vec){0.28f,0.20f,0.25f},rubber,false);
        suit_shape(cam,pose,add(ankle,(Vec){0,-0.10f,0.18f}),
                   (Vec){0.31f,0.29f,0.46f},0x828e8e,false);
        Vec cuff = add(elbow,mul(sub(wrist,elbow),0.72f));
        suit_shape(cam,pose,cuff,(Vec){0.245f,0.11f,0.23f},stripe,false);
        suit_shape(cam,pose,(Vec){side*0.73f,0.48f,-0.84f},
                   (Vec){0.18f,0.54f,0.23f},0x61777d,false);
    }
}

static void draw_astronauts(Camera cam, const Ship *ship, float time)
{
    for (int i = 0; i < ASTRONAUT_SLOTS; i++) {
        const Astronaut *astronaut = &ship->astronauts[i];
        if (astronaut->remaining <= 0) continue;
        Vec view = camera_point(cam,astronaut->pos);
        if (!world_visible(view,6)) continue;
        float spin = time*0.68f+astronaut->spin;
        float tumble = 0.44f*sinf(spin*0.71f);
        Vec forward = {sinf(spin),0,cosf(spin)};
        Vec right = {cosf(spin)*cosf(tumble),sinf(tumble),-sinf(spin)*cosf(tumble)};
        const float model_scale = 1.65f;
        Camera pose = {astronaut->pos,mul(right,model_scale),
                       mul(cross(forward,right),model_scale),mul(forward,model_scale)};
        draw_suit(cam,pose,spin);
        if (view.z < 24 || view.z > 700) continue;
        Screen mark = project(view);
        int x = (int)mark.x, y = (int)mark.y;
        int pad = (int)clamp(7+focal*4.8f/view.z,8,34);
        if (x-pad < 0 || x+pad >= WIDTH || y-pad < 0 || y+pad >= HEIGHT ||
            depth[y*WIDTH+x] > 1/(view.z-5)) continue;
        uint32_t color = shade(0x71e3d3,0.83f+0.15f*sinf(time*4+astronaut->spin));
        for (int d = 0; d < 4; d++) {
            rect(x-d,y-pad+d,1,1,color);
            rect(x+d,y-pad+d,1,1,color);
            rect(x-d,y+pad-d,1,1,color);
            rect(x+d,y+pad-d,1,1,color);
        }
    }
}

static void draw_missiles(Camera cam, const Ship *ship)
{
    for (int i = 0; i < MISSILE_SLOTS; i++) {
        const Missile *missile = &ship->missiles[i];
        if (missile->state == MISSILE_IMPACT) {
            draw_explosion(cam,missile->pos,missile->age*2.7f);
            float flash = fmaxf(0,1-missile->age*8);
            if (flash > 0) {
                Vec right = mul(cam.right,3.8f*flash);
                Vec up = mul(cam.up,3.8f*flash);
                Vec center = missile->pos;
                triangle(cam,add(center,right),add(center,up),sub(center,right),0xffffce85);
                triangle(cam,add(center,right),sub(center,up),sub(center,right),0xffffa661);
            }
            continue;
        }
        if (missile->state != MISSILE_FLYING) continue;
        Vec direction = unit(missile->velocity);
        Vec right = unit(cross((Vec){0,1,0},direction));
        Vec up = cross(direction,right);
        Camera pose = {missile->pos,right,up,direction};
        const Vec nose_base = {0,0,0.64f}, cone = model_point(pose,(Vec){0,0,1.56f});
        const Vec nozzle = {0,0,-1.34f}, stripe = {0,0,0.31f}, stripe_end = {0,0,0.42f};
        for (int side = 0; side < 8; side++) {
            float a = side*pi/4, b = (side+1)*pi/4;
            Vec f0 = aircraft_ring(nose_base,0.20f,0.20f,a);
            Vec f1 = aircraft_ring(nose_base,0.20f,0.20f,b);
            Vec n0 = aircraft_ring(nozzle,0.17f,0.17f,a);
            Vec n1 = aircraft_ring(nozzle,0.17f,0.17f,b);
            aircraft_quad(cam,pose,n0,n1,f1,f0,0xaab4af);
            ship_face(cam,model_point(pose,f0),model_point(pose,f1),cone,0x535f68);
            Vec s0 = aircraft_ring(stripe,0.207f,0.207f,a);
            Vec s1 = aircraft_ring(stripe,0.207f,0.207f,b);
            Vec s2 = aircraft_ring(stripe_end,0.207f,0.207f,b);
            Vec s3 = aircraft_ring(stripe_end,0.207f,0.207f,a);
            aircraft_quad(cam,pose,s0,s1,s2,s3,0x9b6946);
            if (side%2 == 0) {
                Vec base = aircraft_ring((Vec){0,0,-0.65f},0.17f,0.17f,a);
                Vec tip = aircraft_ring((Vec){0,0,-1.15f},0.46f,0.46f,a);
                Vec rear = aircraft_ring((Vec){0,0,-1.28f},0.17f,0.17f,a);
                ship_face(cam,model_point(pose,base),model_point(pose,tip),
                          model_point(pose,rear),0x6a767b);
            }
        }
        // A tight exhaust flame starts at the nozzle and fades into the trail.
        float length = fminf(16,missile->age*490+1.6f);
        Vec rear = model_point(pose,nozzle);
        Vec middle = sub(rear,mul(direction,length*0.24f));
        Vec tail = sub(rear,mul(direction,length));
        Vec ring[] = {right,up};
        for (int axis = 0; axis < 2; axis++) {
            Vec core = mul(ring[axis],0.19f), fade = mul(ring[axis],0.11f);
            triangle(cam,sub(rear,core),add(rear,core),add(middle,fade),0xffffdeaa);
            triangle(cam,sub(rear,core),add(middle,fade),sub(middle,fade),0xffffa159);
            triangle(cam,sub(middle,fade),add(middle,fade),tail,0xff88442e);
        }
    }
}

static const unsigned char hud_glyphs[128][7] = {
    ['(']={2,4,8,8,8,4,2}, [')']={8,4,2,2,2,4,8},
    ['A']={14,17,17,31,17,17,17}, ['B']={30,17,17,30,17,17,30},
    ['C']={15,16,16,16,16,16,15}, ['F']={31,16,16,30,16,16,16},
    ['Q']={14,17,17,17,21,18,13}, ['X']={17,17,10,4,10,17,17},
    ['D']={30,17,17,17,17,17,30}, ['E']={31,16,16,30,16,16,31},
    ['G']={14,17,16,23,17,17,15}, ['H']={17,17,17,31,17,17,17},
    ['I']={14,4,4,4,4,4,14}, ['K']={17,18,20,24,20,18,17},
    ['L']={16,16,16,16,16,16,31},
    ['N']={17,25,25,21,19,19,17}, ['O']={14,17,17,17,17,17,14},
    ['P']={30,17,17,30,16,16,16}, ['R']={30,17,17,30,20,18,17},
    ['S']={15,16,16,14,1,1,30}, ['T']={31,4,4,4,4,4,4},
    ['U']={17,17,17,17,17,17,14}, ['W']={17,17,17,21,21,27,17},
    ['Y']={17,17,10,4,4,4,4},
    ['0']={14,17,19,21,25,17,14}, ['1']={4,12,4,4,4,4,14},
    ['2']={14,17,1,2,4,8,31}, ['3']={30,1,1,14,1,1,30},
    ['4']={2,6,10,18,31,2,2}, ['5']={31,16,16,30,1,1,30},
    ['6']={14,16,16,30,17,17,14}, ['7']={31,1,2,4,8,8,8},
    ['8']={14,17,17,14,17,17,14}, ['9']={14,17,17,15,1,1,14},
    ['+']={0,4,4,31,4,4,0}, ['-']={0,0,0,31,0,0,0},
    ['/']={1,1,2,4,8,16,16}
};

static void hud_text(int x, int y, int scale, const char *message, uint32_t color)
{
    for (; *message; message++, x+=6*scale) {
        const unsigned char *glyph = hud_glyphs[(unsigned char)*message&127];
        for (int row = 0; row < 7; row++)
            for (int col = 0; col < 5; col++)
                if (glyph[row] & (16u >> col))
                    rect(x+col*scale,y+row*scale,scale,scale,color);
    }
}

static void center_text(int y, int scale, const char *message, uint32_t color)
{
    hud_text((WIDTH-((int)strlen(message)*6-1)*scale)/2,y,scale,message,color);
}

static void instrument_text(int x, int y, int scale, const char *message, uint32_t color)
{
    static const unsigned char glyphs[128][5] = {
        ['B']={14,9,14,9,14}, ['C']={7,8,8,8,7}, ['D']={14,9,9,9,14},
        ['E']={15,8,14,8,15}, ['G']={7,8,11,9,7}, ['H']={9,9,15,9,9},
        ['I']={7,2,2,2,7}, ['K']={9,10,12,10,9}, ['L']={8,8,8,8,15}, ['M']={9,15,15,9,9},
        ['N']={9,13,11,9,9},
        ['O']={6,9,9,9,6}, ['P']={14,9,14,8,8}, ['R']={14,9,14,10,9},
        ['S']={7,8,6,1,14}, ['T']={15,6,6,6,6}, ['U']={9,9,9,9,6},
        ['W']={9,9,9,15,6},
        ['0']={6,11,9,13,6}, ['1']={2,6,2,2,2}, ['2']={14,1,6,8,15},
        ['3']={14,1,6,1,14}, ['4']={9,9,15,1,1}, ['5']={15,8,14,1,14},
        ['6']={7,8,14,9,6}, ['7']={15,1,2,4,4}, ['8']={6,9,6,9,6},
        ['9']={6,9,7,1,14}, ['+']={0,2,7,2,0}, ['-']={0,0,7,0,0},
        ['/']={1,1,2,4,8},
    };
    for (; *message; message++, x+=5*scale) {
        const unsigned char *glyph = glyphs[(unsigned char)*message&127];
        for (int row = 0; row < 5; row++)
            for (int col = 0; col < 4; col++)
                if (glyph[row] & (8u >> col))
                    rect(x+col*scale,y+row*scale,scale,scale,color);
    }
}

static void hud_shade(int x, int y, int w, int h, uint32_t color, float alpha)
{
    for (int j = y; j < y+h; j++)
        for (int i = x; i < x+w; i++) {
            int index = visor_active ? visor_pixel(i,j) : j*WIDTH+i;
            pixels[index] = mix_color(pixels[index],color,alpha);
        }
}

static void hud_frame(int x, int y, int w, int h)
{
    const uint32_t accent = 0xff416e78;
    hud_shade(x,y,w,h,0x07141e,0.48f);
    rect(x,y,1,6,accent);
    rect(x,y,9,1,accent);
    rect(x+w-1,y+h-6,1,6,accent);
    rect(x+w-9,y+h-1,9,1,accent);
}

static int heading_degrees(float yaw)
{
    int heading = (int)lroundf(yaw*(180/pi))%360;
    return heading < 0 ? heading+360 : heading;
}

static void draw_artificial_horizon(int cx, int cy, const Ship *ship)
{
    const int radius = 24;
    const uint32_t sky = 0xff24475e, ground = 0xff614b3c;
    const uint32_t aircraft = 0xfff0cc92;
    Camera pose = orientation(ship);
    float roll_x = pose.right.y, roll_y = pose.up.y;
    float horizon_length = fmaxf(hypotf(roll_x,roll_y),0.001f);
    for (int y = -radius; y <= radius; y++) {
        for (int x = -radius; x <= radius; x++) {
            int distance = x*x+y*y;
            if (distance > radius*radius) continue;
            float u = (float)x/radius, v = -(float)y/radius;
            float ray_z = 0.88f;
            float altitude = (u*roll_x+v*roll_y+pose.forward.y*ray_z)/
                             sqrtf(u*u+v*v+ray_z*ray_z);
            uint32_t color = altitude >= 0 ? sky : ground;
            float line = 1-smoothstep(fabsf(altitude)*34);
            float across = fabsf(u*roll_y-v*roll_x)/horizon_length;
            if (across < 0.40f) {
                for (int mark = 1; mark <= 3; mark++) {
                    if (across > (mark%2 ? 0.25f : 0.39f)) continue;
                    float angle = sinf(mark*pi/18);
                    float strength = 1-smoothstep(fabsf(fabsf(altitude)-angle)*41);
                    line = fmaxf(line,strength*0.65f);
                }
            }
            color = mix_color(color,0xd3e0df,line);
            if (distance >= (radius-1)*(radius-1)) color = 0xff638592;
            pixels[visor_active ? visor_pixel(cx+x,cy+y) : (cy+y)*WIDTH+cx+x] = color;
        }
    }
    rect(cx-14,cy,9,1,aircraft);
    rect(cx+6,cy,9,1,aircraft);
    rect(cx-6,cy,1,3,aircraft);
    rect(cx+6,cy,1,3,aircraft);
    rect(cx-1,cy,3,1,aircraft);
    rect(cx-2,cy-radius-4,5,1,aircraft);
    rect(cx-1,cy-radius-3,3,1,aircraft);
}

static int speed_graph_y(float speed)
{
    return 13-(int)lroundf(clamp(speed/310,0,1)*12)+
           (int)lroundf(clamp(-speed/37,0,1)*2);
}

static void draw_speed_history(int x, int y, const Ship *ship)
{
    hud_shade(x,y,SPEED_SAMPLES,16,0x081b25,0.44f);
    for (int i = 0; i < SPEED_SAMPLES; i += 4) rect(x+i,y+13,1,1,0xff3f636b);
    int previous = speed_graph_y(ship->speed_history[ship->next_sample]);
    for (int i = 0; i < SPEED_SAMPLES; i++) {
        unsigned index = (ship->next_sample+i)%SPEED_SAMPLES;
        int current = speed_graph_y(ship->speed_history[index]);
        int top = current < previous ? current : previous;
        rect(x+i,y+top,1,abs(previous-current)+1,0xff5eb5bf);
        previous = current;
    }
    rect(x+SPEED_SAMPLES-1,y+previous,1,1,0xffb7e5df);
}

static void draw_flight_hud(const Ship *ship, float flame)
{
    const uint32_t dim = 0xff789ca5, readout = 0xffc1e6e9, warm = 0xffffcc83;
    const int panel_x = 11, panel_y = HEIGHT-72;
    int panel_top = ship->dogfight ? 10 : 19;
    hud_frame(panel_x,panel_y-panel_top,124,61+panel_top);
    char score[16];
    snprintf(score,sizeof score,"%03u",ship->shutdowns);
    instrument_text(panel_x+6,panel_y-5,1,"KILLS",dim);
    instrument_text(panel_x+61,panel_y-5,1,score,readout);
    if (!ship->dogfight) {
        snprintf(score,sizeof score,"%03u",ship->rescued);
        instrument_text(panel_x+6,panel_y-14,1,"RESCUED",dim);
        instrument_text(panel_x+61,panel_y-14,1,score,readout);
    }
    if (fmaxf(fabsf(ship->yaw_thrust),fabsf(ship->pitch_thrust)) > 0.03f)
        instrument_text(panel_x+99,panel_y-5,1,"RCS",0xff80dce5);
    instrument_text(panel_x+6,panel_y+9,1,"SPD",dim);
    char speed[8], attitude[32], heading[12];
    snprintf(speed,sizeof speed,"%+04d",(int)lroundf(ship->speed));
    instrument_text(panel_x+24,panel_y+6,2,speed,readout);
    instrument_text(panel_x+65,panel_y+10,1,"U/S",dim);
    draw_speed_history(panel_x+85,panel_y+5,ship);
    Camera pose = orientation(ship);
    snprintf(attitude,sizeof attitude,"PITCH %+03d  ROLL %+03d",
             (int)lroundf(asinf(clamp(pose.forward.y,-1,1))*(180/pi)),
             (int)lroundf(-atan2f(pose.right.y,pose.up.y)*(180/pi)));
    instrument_text(panel_x+6,panel_y+25,1,attitude,readout);

    bool boosting = flame > 1;
    instrument_text(panel_x+6,panel_y+38,1,"BOOST",boosting ? warm : dim);
    float boost = clamp((ship->speed-125)/185,0,1);
    for (int i = 0; i < 12; i++) {
        float level = clamp(boost*12-i,0,1);
        uint32_t color = mix_color(0x20333d,boosting ? warm : 0x6bb2bd,level);
        rect(panel_x+37+i*7,panel_y+38,5,4,color);
    }

    unsigned remaining = MISSILE_CAPACITY-ship->missiles_used;
    char ammo[12];
    snprintf(ammo,sizeof ammo,"%02u/%02u",remaining,(unsigned)MISSILE_CAPACITY);
    bool reloading = ship->reload_time > 0;
    instrument_text(panel_x+6,panel_y+49,1,reloading ? "RLD" : "MSL",
                    reloading || !remaining ? warm : dim);
    instrument_text(panel_x+27,panel_y+49,1,ammo,remaining ? readout : warm);
    for (unsigned i = 0; i < MISSILE_CAPACITY; i++) {
        float level = reloading ? clamp((1-ship->reload_time/reload_seconds)*MISSILE_CAPACITY-i,0,1)
                               : (float)(i < remaining);
        uint32_t color = mix_color(0x263542,reloading ? 0xffcc83 : 0x7dced7,level);
        rect(panel_x+58+(int)i*3,panel_y+50,2,3,color);
    }
    instrument_text(panel_x+103,panel_y+49,1,"L/R",dim);

    const int horizon_x = WIDTH-49, horizon_y = HEIGHT-52;
    hud_frame(horizon_x-37,horizon_y-37,75,78);
    draw_artificial_horizon(horizon_x,horizon_y,ship);
    snprintf(heading,sizeof heading,"HDG %03d",heading_degrees(atan2f(pose.forward.x,pose.forward.z)));
    instrument_text(horizon_x-17,horizon_y+34,1,heading,readout);
}

static void advance_chase_motion(ChaseMotion *motion, const Ship *ship,
                                 float steer, float climb, float acceleration, float dt)
{
    float travel = clamp(ship->speed/90,-0.4f,1);
    Vec target = {-steer*travel*2.0f, -climb*travel*1.35f,
                  clamp(acceleration/boost_acceleration,-0.65f,1)*1.8f};
    // Exact critically damped spring step for a constant target over this frame.
    const float frequency = 9;
    float decay = expf(-frequency*dt);
    Vec error = sub(motion->offset,target);
    Vec slope = add(motion->velocity,mul(error,frequency));
    motion->offset = add(target,mul(add(error,mul(slope,dt)),decay));
    motion->velocity = mul(sub(motion->velocity,mul(slope,frequency*dt)),decay);
}

static Camera chase_camera(const Ship *ship, float time, float orbit, float elevation,
                           Vec motion)
{
    Camera pose = orientation(ship);
    Camera cam = pose;
    float angle = clamp(0.316f+elevation,-1.25f,1.25f);
    float chase_distance = 18.5f+motion.z;
    float horizontal = chase_distance*cosf(angle);
    Vec around = add(mul(pose.forward,-horizontal*cosf(orbit)),
                     mul(pose.right,horizontal*sinf(orbit)));
    Vec camera_offset = add(around,mul(pose.up,chase_distance*sinf(angle)));
    camera_offset = add(camera_offset,add(mul(pose.right,motion.x),mul(pose.up,motion.y)));
    Vec desired = add(cam.eye,camera_offset);
    while (hangar_distance(desired,NULL) < 2 && length(camera_offset) > 0.01f) {
        camera_offset = mul(camera_offset,0.5f);
        desired = add(cam.eye,camera_offset);
    }
    for (size_t i = 0; i < body_count; i++) {
        while (body_distance(&bodies[i],desired,time) < 2 && length(camera_offset) > 0.01f) {
            camera_offset = mul(camera_offset,0.5f);
            desired = add(cam.eye,camera_offset);
        }
    }
    cam.eye = desired;
    Vec focus = add(pose.eye,add(mul(pose.forward,2.0f),mul(pose.up,3.8f)));
    cam.forward = unit(sub(focus,cam.eye));
    Vec camera_up = add(pose.up,mul(pose.right,motion.x*0.026f));
    cam.right = unit(cross(camera_up,cam.forward));
    cam.up = cross(cam.forward,cam.right);
    return cam;
}

static Camera flight_camera(const Ship *ship, float time, float orbit, float elevation)
{
    return chase_camera(ship,time,orbit,elevation,(Vec){0});
}

static Vec crosshair_target(const Ship *ship, Camera cam, float time)
{
    const float range = 3000;
    Vec target;
    bool hit_body = missile_contact(cam.eye,cam.forward,range,time,&target);
    float limit = hit_body ? length(sub(target,cam.eye)) : range;
    if (enemy_contact(ship,cam.eye,cam.forward,limit,&target) >= 0 || hit_body) return target;
    return add(cam.eye,mul(cam.forward,range));
}

static void draw_red_sky(Camera cam)
{
    for (int y = 0; y < HEIGHT; y += 4) {
        float v = (HEIGHT*0.5f-y)/focal;
        for (int x = 0; x < WIDTH; x += 4) {
            float u = (x-WIDTH*0.5f)/focal;
            Vec ray = add(cam.forward,add(mul(cam.right,u),mul(cam.up,v)));
            float haze = 0.43f+0.21f*sinf(2.6f*ray.x-3.1f*ray.y+ray.z)+
                         0.24f*sinf(3.2f*ray.z+ray.y-1.6f*ray.x);
            uint32_t color = mix_color(0x16040e,0x510b1e,clamp(haze,0,1));
            rect(x,y,4,HEIGHT-y < 4 ? HEIGHT-y : 4,color);
        }
    }
}

static float portal_filament(float band, float offset, const float *strands)
{
    float position = band*70+offset+16;
    int index = (int)position;
    return approach(strands[index],strands[index+1],position-index);
}

static void draw_portal(Camera cam, float time)
{
    Vec location;
    if (!portal_position(&location)) return;
    Vec view = camera_point(cam,location);
    if (view.z < 12 || !world_visible(view,portal_radius*2.85f)) return;
    Screen center = project(view);
    float radius = focal*portal_radius*center.inv_z;
    int left = (int)clamp(floorf(center.x-radius*2.85f),0,WIDTH-1);
    int right = (int)clamp(ceilf(center.x+radius*2.85f),0,WIDTH-1);
    int top = (int)clamp(floorf(center.y-radius*1.94f),0,HEIGHT-1);
    int bottom = (int)clamp(ceilf(center.y+radius*1.94f),0,HEIGHT-1);
    float strands[104];
    for (size_t i = 0; i < sizeof strands/sizeof strands[0]; i++)
        strands[i] = 0.62f+0.17f*sinf(i*0.51f+time*0.34f)+
                     0.063f*sinf(i*1.14f-time*0.22f);
    const uint32_t ember = red_dimension ? 0x9c2114 : 0x8e1c0c;
    const uint32_t gold = red_dimension ? 0xff7626 : 0xff8e29;
    const uint32_t hot = red_dimension ? 0xffdf96 : 0xffe6a3;
    const float edge = 1.15f/radius;
    const float photon_width = fmaxf(0.010f,0.65f/radius);
    const float rim_extent = 1.012f+photon_width+edge;
    const float detail = smoothstep((radius-14)*0.065f);
    const int stride = radius > 120 ? 2 : 1;
    for (int y = top; y <= bottom; y += stride) {
        float v = (y+0.5f*stride-center.y)/radius;
        for (int x = left; x <= right; x += stride) {
            int index = y*WIDTH+x;
            if (stride == 1 && depth[index] > center.inv_z) continue;
            float u = (x+0.5f*stride-center.x)/radius;
            float a = u*0.999f+v*0.045f, b = v*0.999f-u*0.045f;
            float radial_squared = a*a+b*b;
            float midline = 0.19f+0.045f*(1-clamp(a*a,0,1));
            float lane = fabsf(b-midline);
            float thickness = 0.115f+0.075f*clamp(fabsf(a)*0.46f,0,1);
            // Use the widest possible flare so the cull cannot clip the arches.
            if (radial_squared > rim_extent*rim_extent && lane >= thickness &&
                a*a*(0.66f*0.66f)+b*b >= 1.76f*1.76f) continue;
            float radial = sqrtf(radial_squared);
            float shadow = smoothstep((radial-0.98f)/edge);
            float favor = 0.78f-0.21f*clamp(a,-1,1);
            float photon = 1-smoothstep((fabsf(radial-1.012f)-photon_width)/edge);

            float upper = 1-smoothstep((b-midline+0.14f)*3.57f);
            float arc_radius = approach(1.54f,1.76f,upper);
            float flare = 1-0.34f*upper*(1-smoothstep((midline-b)*1.32f));
            float arch_distance = sqrtf(a*a*flare*flare+b*b);
            float band = clamp((arch_distance-1.085f)/(arc_radius-1.085f),0,1);
            float arch = smoothstep((arch_distance-1.05f)*13)*
                         (1-smoothstep((band-0.61f)*2.56f));
            arch *= smoothstep(lane*8.6f);
            float arc_light = arch > 0 ? arch*approach(0.62f,
                portal_filament(band,a*3.4f,strands),detail)*favor : 0;

            float disk = 1-smoothstep(lane/thickness);
            float wing = smoothstep((2.85f-fabsf(a))*0.72f);
            float grain = disk > 0 ? approach(0.62f,
                portal_filament(lane/thickness,a*4.8f,strands),detail) : 0;
            float disk_light = disk*wing*(0.66f+0.33f*grain)*favor;
            if (shadow >= 1 && photon <= 0 && arch <= 0 && disk_light <= 0) continue;

            float intensity = clamp(arc_light*1.20f+disk_light*1.30f,0,1);
            float glow = clamp(arch*0.59f+disk*wing*0.48f,0,1);
            float highlight = intensity*intensity*0.73f;
            float rim = photon*(0.30f+0.47f*favor)*(1-disk*0.62f);
            bool opaque = radial <= 1 || intensity > 0.14f || photon > 0.12f;
            uint32_t color = mix_color(0x000003,0,shadow);
            color = mix_color(color,ember,glow);
            color = mix_color(color,gold,intensity);
            color = mix_color(color,hot,highlight+rim*(1-highlight));
            float background = shadow*(1-glow)*(1-intensity)*(1-highlight)*(1-rim);
            for (int dy = 0; dy < stride && y+dy <= bottom; dy++) {
                for (int dx = 0; dx < stride && x+dx <= right; dx++) {
                    int pixel = index+dy*WIDTH+dx;
                    if (depth[pixel] > center.inv_z) continue;
                    uint32_t base = shade(pixels[pixel],background);
                    pixels[pixel] = color+(base&0x00ffffffu);
                    if (opaque) depth[pixel] = center.inv_z;
                }
            }
        }
    }
}

static Vec tunnel_point(float z, float angle, float radius_scale, float progress)
{
    float offset = z*0.043f;
    float bend = smoothstep(z/62)*2.6f;
    float radius = (8.5f+2.1f*sinf(z*0.027f+progress*4))*radius_scale;
    angle += z*0.008f+progress*1.6f;
    return (Vec){bend*sinf(offset+progress*4)+radius*cosf(angle),
                 bend*cosf(offset*0.81f-progress*3)+radius*sinf(angle),z};
}

static void draw_tunnel(Camera cam, float progress, float rush, float red)
{
    const uint32_t outer = mix_color(0x463171,0x7d3129,red);
    const uint32_t inner = mix_color(0x9e91ff,0xff9358,red);
    for (int rail = 0; rail < 16; rail++) {
        float angle = rail*2*pi/16;
        float width = rail%4 == 0 ? 0.018f : 0.009f;
        for (int z = 5; z < 175; z += 8) {
            Vec a = tunnel_point(z,angle,1,progress);
            Vec b = tunnel_point(z,angle+width,1,progress);
            Vec c = tunnel_point(z+8,angle+width,1,progress);
            Vec d = tunnel_point(z+8,angle,1,progress);
            uint32_t tint = shade(outer,0.61f+0.20f*cosf(z*0.08f-progress*15));
            triangle(cam,a,b,c,tint);
            triangle(cam,a,c,d,tint);
        }
    }

    float travel = progress*(58+progress*121);
    for (int ring = 0; ring < 15; ring++) {
        float z = 4+fmodf(ring*16.0f+240-travel,240);
        float thickness = 0.30f+1.05f*rush;
        uint32_t tint = mix_color(outer,inner,0.16f+0.27f*(1-clamp(z/180,0,1)));
        for (int i = 0; i < 32; i++) {
            float a = i*pi/16, b = a+(i%4 == 3 ? 0.10f : pi/16);
            Vec p = tunnel_point(z,a,1,progress);
            Vec q = tunnel_point(z,b,1,progress);
            Vec r = tunnel_point(z+thickness,b,1,progress);
            Vec s = tunnel_point(z+thickness,a,1,progress);
            triangle(cam,p,q,r,tint);
            triangle(cam,p,r,s,tint);
        }
    }
}

static void draw_tunnel_stars(Camera cam, float progress, float rush, float red)
{
    float travel = progress*(73+progress*154);
    uint32_t light = mix_color(0xe4ddff,0xffd5a5,red);
    uint32_t fringe = mix_color(0x6953b5,0xa53d36,red);
    for (unsigned i = 0; i < 158; i++) {
        uint64_t seed = i*UINT64_C(549773)+17;
        float angle = fraction(seed)*2*pi;
        float radius = 0.22f+fraction(seed+1)*0.74f;
        float z = 3+fmodf(240*fraction(seed+2)+240-travel,240);
        float stretch = (0.50f+fraction(seed+3))*(0.39f+38*rush*rush);
        Vec head = tunnel_point(z,angle,radius,progress);
        Vec tail = tunnel_point(z+stretch,angle,radius,progress);
        Vec halfway = add(head,mul(sub(tail,head),0.29f));
        Vec across = unit(cross(head,sub(tail,head)));
        if (dot(across,across) < 0.1f) across = cam.right;
        Vec span = mul(across,0.030f+0.075f*fraction(seed+4));
        triangle(cam,sub(head,span),add(head,span),halfway,shade(light,0.74f+0.26f*rush));
        triangle(cam,sub(head,mul(span,1.35f)),add(halfway,mul(span,0.64f)),tail,
                 shade(fringe,0.57f+0.40f*rush));
    }
}

static void draw_transit(const Ship *ship, float blend)
{
    static uint32_t surroundings[MAX_PIXELS];
    if (blend < 1) memcpy(surroundings,pixels,(size_t)WIDTH*HEIGHT*sizeof *surroundings);
    float progress = clamp(ship->transit/transit_duration,0,1);
    bool from_red = red_dimension != (progress >= 0.5f);
    float color_shift = smoothstep((progress-0.31f)*2.65f);
    float red = from_red ? 1-color_shift : color_shift;
    uint32_t darkness = mix_color(0x080714,0x14050d,red);
    for (int i = 0; i < WIDTH*HEIGHT; i++) pixels[i] = darkness;
    memset(depth,0,(size_t)WIDTH*HEIGHT*sizeof *depth);

    float rush = sinf(pi*progress);
    Camera camera = {{0,0,0},{1,0,0},{0,1,0},{0,0,1}};
    draw_tunnel(camera,progress,rush,red);
    draw_tunnel_stars(camera,progress,rush,red);
    Vec forward = unit((Vec){0.22f*sinf(2*pi*progress-0.4f),
                              0.055f*cosf(pi*progress),1});
    Vec right = unit(cross((Vec){0,1,0},forward));
    float pinch = 1-0.27f*rush;
    Camera jet = {{1.55f*sinf(progress*3.6f),-1.6f,19+17*progress},
                  mul(right,pinch),mul(cross(forward,right),pinch),
                  mul(forward,1+1.70f*rush*rush)};
    draw_spacefighter(camera,jet,-0.26f*rush,0.42f+0.25f*rush,ship->transit);

    if (blend < 1)
        for (int i = 0; i < WIDTH*HEIGHT; i++)
            pixels[i] = mix_color(surroundings[i],pixels[i],blend);
}

static void draw_launch_hangar(Camera cam, float time)
{
    Vec center;
    if (!hangar_position(&center) ||
        !world_visible(camera_point(cam,center),245)) return;
    Camera bay = {center,{1,0,0},{0,1,0},{0,0,1}};
    for (size_t i = 0; i < sizeof hangar_shell/sizeof hangar_shell[0]; i++)
        wreck_box(cam,bay,hangar_shell[i].center,hangar_shell[i].half,hangar_shell[i].color);
    for (int rib = 0; rib < 6; rib++) {
        float z = -37+21*rib;
        uint32_t steel = rib == 5 ? 0x67717a : 0x45535e;
        wreck_box(cam,bay,(Vec){0,27,z},(Vec){50,2.4f,1.8f},steel);
        for (int side = -1; side <= 1; side += 2) {
            float x = side*48;
            wreck_box(cam,bay,(Vec){x,0.5f,z},(Vec){1.4f,26,1.6f},steel);
            wreck_box(cam,bay,(Vec){side*39,-24.2f,z+4},(Vec){8,1.8f,3.8f},0x3e4c59);
            float stripe = side*22;
            float light = 0.63f+0.37f*fmaxf(0,sinf(time*4-rib*0.83f));
            Vec a = {stripe-0.65f,-25.94f,z+2}, b = {stripe+0.65f,-25.94f,z+2};
            aircraft_emissive(cam,bay,a,b,add(b,(Vec){0,0,9}),add(a,(Vec){0,0,9}),
                              shade(0xf4af62,light));
            x = side*46.5f;
            aircraft_emissive(cam,bay,(Vec){x,9,z-0.71f},(Vec){x,19,z-0.71f},
                (Vec){x,19,z+0.71f},(Vec){x,9,z+0.71f},shade(0x84bfd0,light));
        }
    }

    float pass = floorf(time/9);
    float phase = time-pass*9;
    if (phase > 4.1f || length(sub(cam.eye,center)) > 900) return;
    float sign = fmodf(pass,2) < 1 ? 1 : -1;
    Vec forward = unit((Vec){sign,0.015f,0.22f});
    Vec right = unit(cross((Vec){0,1,0},forward));
    for (int i = 0; i < 2; i++) {
        Vec position = add(center,(Vec){sign*(-180+phase*102-i*31),
                                       7+i*10+4*sinf(phase*1.6f),153+i*18+phase*9});
        Camera pose = {position,right,cross(forward,right),forward};
        draw_spacefighter(cam,pose,-sign*0.18f,0.6f,time);
    }
}

static void draw_flight_scene(const Ship *ship, Camera cam, float time)
{
    if (red_dimension) draw_red_sky(cam);
    else for (int i = 0; i < WIDTH*HEIGHT; i++) pixels[i] = void_color;
    memset(depth,0,(size_t)WIDTH*HEIGHT*sizeof *depth);
    draw_deep_sky(cam,time);
    draw_sun(cam,time);
    draw_stars(cam,time);
    draw_world(cam,ship->pos,time);
    draw_portal(cam,time);
    draw_launch_hangar(cam,time);
    draw_enemies(cam,ship,time);
    draw_astronauts(cam,ship,time);
    draw_missiles(cam,ship);
    if (ship->dogfight) draw_hostile_shots(cam,ship);
}

static void draw_enemy_blasts(Camera cam, const Ship *ship, float time)
{
    for (int i = 0; i < ENEMY_SLOTS; i++)
        if (ship->enemy_blasts[i].active)
            draw_explosion(cam,ship->enemy_blasts[i].pos,time-ship->enemy_blasts[i].started);
}

static void draw_frame(const Ship *ship, float flame, float time, Camera cam)
{
    static uint32_t crash_scene[MAX_PIXELS];
    static float crash_depth[MAX_PIXELS];
    static Camera crash_camera;
    static bool crash_cached;
    if (ship->dead) {
        if (!crash_cached || ship->crash_time == 0) {
            crash_camera = cam;
            draw_flight_scene(ship,crash_camera,time);
            memcpy(crash_scene,pixels,(size_t)WIDTH*HEIGHT*sizeof *crash_scene);
            memcpy(crash_depth,depth,(size_t)WIDTH*HEIGHT*sizeof *crash_depth);
            crash_cached = true;
        } else {
            memcpy(pixels,crash_scene,(size_t)WIDTH*HEIGHT*sizeof *crash_scene);
            memcpy(depth,crash_depth,(size_t)WIDTH*HEIGHT*sizeof *crash_depth);
        }
        draw_ship_crash(crash_camera,ship);
        draw_enemy_blasts(crash_camera,ship,time);
        if (ship->crash_time >= 0.48f && fmodf(ship->crash_time-0.48f,0.9f) < 0.58f)
            center_text(62,4,"YOU ARE DEAD",0xffff755e);
        if (ship->crash_time >= 0.48f)
            center_text(100,2,"PRESS R TO RESTART",0xffe0d9d4);
        return;
    }
    crash_cached = false;
    float transit_blend = 0;
    if (ship->transit > 0) {
        float progress = ship->transit/transit_duration;
        transit_blend = smoothstep(fminf(progress,1-progress)*5.5f);
        if (transit_blend >= 1) {
            draw_transit(ship,1);
            return;
        }
    }
    draw_flight_scene(ship,cam,time);
    draw_enemy_blasts(cam,ship,time);
    Camera pose = orientation(ship);
    draw_fighter(cam,pose,ship->aileron,flame,time,ship->transit > 0 ? NULL : ship);
    if (ship->transit > 0) {
        draw_transit(ship,transit_blend);
        return;
    }

    uint32_t dim = 0xff525c64;
    rect(WIDTH/2-9,HEIGHT/2,4,1,dim);
    rect(WIDTH/2+6,HEIGHT/2,4,1,dim);
    rect(WIDTH/2,HEIGHT/2-9,1,4,dim);
    rect(WIDTH/2,HEIGHT/2+6,1,4,dim);
    if (ship->hit_flash > 0) {
        float fade = ship->hit_flash/0.42f;
        for (int i = 0; i < WIDTH*HEIGHT; i++)
            pixels[i] = mix_color(pixels[i],0xdb231c,0.19f*fade*fade);
    }
    prepare_visor();
    visor_active = true;
    draw_flight_hud(ship,flame);
    visor_active = false;
}

static void update_title(SDL_Window *window, const Ship *ship, const Audio *audio, float time)
{
    if (ship->dead) {
        SDL_SetWindowTitle(window,GAME_TITLE "  |  YOU ARE DEAD  |  Press R to restart");
        return;
    }
    const char *nearest = "Open space";
    float distance = INFINITY;
    for (size_t i = 0; i < body_count; i++) {
        const Planet *p = &bodies[i].planet;
        float gap = body_distance(&bodies[i],ship->pos,time);
        if (gap < distance) {
            distance = gap;
            nearest = p->name;
        }
    }
    char target[64];
    if (isfinite(distance)) snprintf(target,sizeof target,"%s %.0f u",nearest,distance);
    else snprintf(target,sizeof target,"%s",nearest);
    Vec portal;
    char navigation[60] = "";
    if (portal_position(&portal))
        snprintf(navigation,sizeof navigation," | Black hole %.0f u",
                  length(sub(ship->pos,portal)));
    char title[270];
    snprintf(title,sizeof title,
             GAME_TITLE "  |  %s%s%s  |  %+.0f u/s  |  %s  |  Z S pitch / Q D yaw / A E roll / Shift boost / R reset / F radio %s",
             ship->dogfight ? "Dogfight (Beta)  |  " : "",
             red_dimension ? "Red dimension" : "Default dimension",navigation,
             ship->speed,target,audio->radio.enabled ? "on" : "off");
    SDL_SetWindowTitle(window,title);
}

static bool smoke_test(const Audio *audio)
{
    for (int direction = -1; direction <= 1; direction += 2) {
        Ship loop = {.pitch_rate = direction*max_pitch_rate};
        const float step = 2*pi/(max_pitch_rate*240);
        for (int i = 0; i < 240; i++) {
            fly(&loop,0,(float)direction,0,0,false,false,step,i*step);
            if (i == 119 && orientation(&loop).up.y > -0.99f) return false;
        }
        if (loop.dead || orientation(&loop).forward.z < 0.999f ||
            orientation(&loop).up.y < 0.999f) return false;
    }
    for (int direction = -1; direction <= 1; direction += 2) {
        Ship rolling = {.roll_rate = direction*max_roll_rate};
        const float step = 2*pi/(max_roll_rate*240);
        for (int i = 0; i < 240; i++) {
            fly(&rolling,0,0,(float)direction,0,false,false,step,i*step);
            Camera pose = orientation(&rolling);
            if (i == 59 && pose.right.y*direction < 0.999f) return false;
            if (i == 119) {
                if (pose.up.y > -0.999f) return false;
                Ship inverted = rolling;
                fly(&inverted,0,1,0,0,false,false,step,i*step);
                if (orientation(&inverted).forward.y >= 0) return false;
            }
        }
        Camera pose = orientation(&rolling);
        if (pose.up.y < 0.999f || pose.forward.z < 0.999f) return false;
    }
    Ship pitching = {.speed = 100};
    fly(&pitching,0,1,0,0,false,false,0.1f,0);
    float nose_rise = orientation(&pitching).forward.y;
    if (!pitching.pitch_commanded || pitching.pitch_thrust != 1 || pitching.elevator <= 0 ||
        pitching.pitch_rate <= 0 || pitching.pitch_rate >= max_pitch_rate ||
        pitching.pos.y <= 0 || pitching.pos.y >= nose_rise*10) return false;
    fly(&pitching,0,-1,0,0,false,false,0.03f,0.1f);
    if (pitching.pitch_rate <= 0 || orientation(&pitching).forward.y <= nose_rise) return false;
    fly(&pitching,0,0,0,0,false,false,0.1f,0.13f);
    if (pitching.pitch_rate != 0 || pitching.pitch_commanded || pitching.pitch_thrust >= 0) return false;
    float lag = pitching.pitch_lag;
    fly(&pitching,0,0,0,0,false,false,0.1f,0.23f);
    if (pitching.pitch_lag >= lag) return false;

    Ship yawing = {0};
    fly(&yawing,1,0,1,0,false,false,0.1f,0);
    if (!yawing.yaw_commanded || yawing.yaw_thrust != 1 || orientation(&yawing).forward.x <= 0 ||
        length(yawing.pos) > 0 || yawing.yaw_rate <= 0 || yawing.yaw_rate >= max_yaw_rate ||
        yawing.roll_rate <= 0 || yawing.roll_rate >= max_roll_rate) return false;
    float yaw_rate = yawing.yaw_rate, roll_rate = yawing.roll_rate;
    fly(&yawing,0,0,0,0,false,false,0.03f,0.1f);
    if (yawing.yaw_commanded || yawing.yaw_thrust >= 0 ||
        yawing.yaw_rate <= 0 || yawing.yaw_rate >= yaw_rate ||
        yawing.roll_rate <= 0 || yawing.roll_rate >= roll_rate) return false;
    fly(&yawing,0,0,0,0,false,false,0.1f,0.13f);
    if (yawing.yaw_rate != 0 || yawing.roll_rate != 0) return false;

    fly(&yawing,1,0,1,0,false,false,0.1f,0.23f);
    fly(&yawing,-1,0,-1,0,false,false,0.03f,0.33f);
    if (yawing.yaw_rate <= 0 || yawing.roll_rate <= 0 || yawing.yaw_thrust >= 0) return false;
    fly(&yawing,-1,0,-1,0,false,false,0.1f,0.36f);
    if (yawing.yaw_rate >= 0 || yawing.roll_rate >= 0) return false;

    if (hangar_distance((Vec){0,0,0},NULL) < 5 ||
        hangar_distance((Vec){52,0,20},NULL) != 0 ||
        hangar_distance((Vec){0,0,85},NULL) < 5) return false;
    Ship rescue = {.encounter_seed = 51};
    advance_enemies(&rescue,10,0);
    if (advance_astronauts(&rescue,10,0) || rescue.encounter_timer != 0 ||
        rescue.rescue_timer != 0) return false;
    for (int i = 0; i < ENEMY_SLOTS; i++)
        if (rescue.enemies[i].remaining > 0) return false;
    for (int i = 0; i < ASTRONAUT_SLOTS; i++)
        if (rescue.astronauts[i].remaining > 0) return false;
    rescue.speed = 25;
    if (advance_astronauts(&rescue,0.02f,0) ||
        rescue.astronauts[ASTRONAUT_SLOTS-1].remaining <= 0 ||
        rescue.rescue_timer > 5.9f) return false;
    rescue.pos = sub(rescue.astronauts[ASTRONAUT_SLOTS-1].pos,(Vec){0,0,10});
    rescue.speed = 0;
    if (!advance_astronauts(&rescue,0.02f,0) || rescue.rescued != 1 ||
        advance_astronauts(&rescue,0.02f,0) || rescue.rescued != 1) return false;

    PlanetAppearance reveal = {0};
    if (planet_draw_scale(&reveal,3300,0) != 0) return false;
    float growing = planet_draw_scale(&reveal,3150,0.5f);
    if (growing <= 0 || growing >= 1 ||
        planet_draw_scale(&reveal,2876,1) < 1.10f ||
        planet_draw_scale(&reveal,2780,1.5f) != 1) return false;
    float previous_scale = 1.001f;
    for (int i = 1; i <= 20; i++) {
        float scale = planet_draw_scale(&reveal,2780+i*25,1.5f+i*0.15f);
        if (scale > previous_scale+0.002f) return false;
        previous_scale = scale;
    }
    if (previous_scale != 0) return false;

    if (heading_degrees(-pi/2) != 270 || heading_degrees(pi/2) != 90) return false;
    Ship attitude = {0};
    draw_artificial_horizon(100,100,&attitude);
    if (pixels[84*WIDTH+112] != 0xff24475e) return false;
    turn_ship(&attitude,0,0,pi);
    draw_artificial_horizon(100,100,&attitude);
    if (pixels[84*WIDTH+112] != 0xff614b3c) return false;
    Ship turning = {.speed = 205};
    turn_ship(&turning,pi/2,0.21f,-0.35f);
    record_speed(&turning,0.10f);
    if (turning.next_sample != 0) return false;
    record_speed(&turning,0.10f);
    if (turning.next_sample != 1 || turning.speed_history[0] != 205) return false;
    draw_flight_hud(&turning,1.35f);
    int kills_k = (HEIGHT-77)*WIDTH+17;
    int rescued_r = (HEIGHT-86)*WIDTH+17;
    if (pixels[kills_k] != 0xff789ca5 || pixels[rescued_r] != 0xff789ca5) return false;
    turning.dogfight = true;
    pixels[rescued_r] = 0xff000000;
    draw_flight_hud(&turning,1.35f);
    if (pixels[kills_k] != 0xff789ca5 || pixels[rescued_r] != 0xff000000) return false;
    if (pixels[(HEIGHT-52)*WIDTH+WIDTH-49] != 0xfff0cc92 ||
        pixels[(HEIGHT-34)*WIDTH+48] != 0xffffcc83 ||
        pixels[(HEIGHT-67+speed_graph_y(205))*WIDTH+127] != 0xffb7e5df ||
        pixels[(HEIGHT-22)*WIDTH+69+3*(MISSILE_CAPACITY-1)] != 0xff7dced7) return false;

    Ship ram = {.dogfight = true, .pos = {0,0,85}, .frame_motion = {0,0,20}};
    ram.enemies[0] = (Enemy){.pos = {0,0,95}, .velocity = {0,0,-200}, .remaining = 1};
    if (move_enemy(&ram,&ram.enemies[0],(Vec){0,0,-40},0) || !ram.dead ||
        ram.enemies[0].remaining > 0 || !ram.enemy_blasts[0].active) return false;

    Ship grace = new_flight(true,51);
    for (int second = 0; second < 5; second++)
        advance_dogfight(&grace,second == 4 ? 0.9f : 1.0f,(float)second);
    if (grace.encounter_seed != 51 || grace.encounter_timer <= 0) return false;
    for (int i = 0; i < ENEMY_SLOTS; i++)
        if (grace.enemies[i].remaining > 0) return false;
    advance_dogfight(&grace,0.11f,5.01f);
    if (grace.encounter_seed == 51) return false;
    for (int i = 0; i < DOGFIGHT_ENEMY_LIMIT; i++)
        grace.enemies[i] = (Enemy){.pos = {0,0,400+i*30}, .velocity = {0,0,-140}, .remaining = 1, .cooldown = 5};
    grace.encounter_timer = 0;
    uint32_t full_seed = grace.encounter_seed;
    advance_dogfight(&grace,0,5.02f);
    if (grace.encounter_seed != full_seed) return false;
    for (int i = DOGFIGHT_ENEMY_LIMIT; i < ENEMY_SLOTS; i++)
        if (grace.enemies[i].remaining > 0) return false;

    Vec lead = hostile_fire_solution((Vec){0,0,400},(Vec){200,0,0});
    if (fabsf(lead.x*hostile_shot_speed-200) > 0.01f || lead.z < 0.95f) return false;
    Ship pass = {.dogfight = true, .pos = {0,0,180}, .speed = 200, .encounter_timer = 10};
    pass.enemies[0] = (Enemy){.pos = {0,0,270}, .velocity = {0,0,-150}, .remaining = 1};
    advance_dogfight(&pass,0.03f,0);
    if (pass.enemies[0].break_time > 0) return false;
    pass.enemies[0].pos.z = 225;
    pass.enemies[0].velocity = (Vec){0,0,-200};
    pass.hostile_shots[0].remaining = 0;
    advance_dogfight(&pass,0.03f,0.03f);
    if (pass.enemies[0].break_time <= 0 || fabsf(pass.enemies[0].velocity.x) < 1 ||
        pass.hostile_shots[0].remaining > 0) return false;
    for (int i = 0; i < 20; i++) advance_dogfight(&pass,0.03f,0.06f+i*0.03f);
    if (pass.dead || pass.enemies[0].remaining <= 0) return false;

    Ship stationary = {.dogfight = true, .pos = {0,0,180}, .encounter_timer = 10};
    stationary.enemies[0] = (Enemy){.pos = {0,0,480}, .heading = {0,0,-1}, .remaining = 1};
    for (int i = 0; i < 30; i++) advance_dogfight(&stationary,0.03f,i*0.03f);
    if (stationary.enemies[0].pos.z >= 450 || stationary.hostile_shots[0].remaining > 0)
        return false;

    Ship duel = {.dogfight = true, .pos = {0,0,180}, .speed = 95, .encounter_timer = 10};
    duel.enemies[0] = (Enemy){.pos = {0,0,400}, .velocity = {0,0,-140}, .remaining = 1};
    advance_dogfight(&duel,0.02f,0);
    if (duel.enemies[0].pos.z >= 400 || length(duel.enemies[0].velocity) > 105.001f ||
        duel.hostile_shots[0].remaining <= 0 ||
        duel.hostile_shots[0].velocity.z >= 0) return false;
    bool clipped = false;
    for (int i = 0; i < 16; i++) clipped |= advance_dogfight(&duel,0.02f,i*0.02f);
    if (!clipped || duel.dead || duel.hit_flash <= 0 || duel.hostile_shots[0].remaining > 0)
        return false;
    Ship crossing = {.dogfight = true, .pos = {12,0,0}, .frame_motion = {24,0,0},
                     .encounter_timer = 10};
    crossing.hostile_shots[0] = (HostileShot){{0,0,16},{0,0,-800},1};
    crossing.hostile_shots[1] = (HostileShot){{0,8,16},{0,0,-800},1};
    if (!advance_dogfight(&crossing,0.04f,0) || crossing.hostile_shots[0].remaining > 0 ||
        crossing.hostile_shots[1].remaining <= 0) return false;
    duel.enemies[0] = (Enemy){.pos = {0,0,22}, .velocity = {0,0,-140}, .remaining = 1};
    duel.missiles[0] = (Missile){{0,0,10},{0,0,800},0,MISSILE_FLYING};
    if (!advance_missiles(&duel,0.02f,0,(Vec){0,0,220}) ||
        duel.enemies[0].remaining > 0 || duel.shutdowns != 1) return false;

    Ship attack = {.pos = {0,0,200}, .speed = 100};
    Enemy target_jet = {.pos = {0,0,345}, .remaining = 1};
    Vec attack_aim;
    if (autopilot_shot(&attack,&target_jet,0,&attack_aim)) return false;
    target_jet.pursuit_time = 0.8f;
    if (!autopilot_shot(&attack,&target_jet,0,&attack_aim)) return false;
    attack.speed = 0;
    if (autopilot_shot(&attack,&target_jet,0,&attack_aim)) return false;
    attack = (Ship){.pos = {-70,0,20}, .speed = 100,
                    .forward = {1,0,0}, .right = {0,0,-1}};
    target_jet.pos = (Vec){30,0,20};
    if (autopilot_shot(&attack,&target_jet,0,&attack_aim)) return false;

    const Vec forward_aim = {0,0,3000};
    Ship loadout = {0};
    for (unsigned i = 0; i < MISSILE_CAPACITY; i++) {
        if (!fire_missile(&loadout,forward_aim) || fire_missile(&loadout,forward_aim)) return false;
        advance_missiles(&loadout,0.20f,0,forward_aim);
    }
    if (loadout.missiles_used != MISSILE_CAPACITY || fire_missile(&loadout,forward_aim)) return false;
    reload_missiles(&loadout);
    advance_missiles(&loadout,0.5f,0,forward_aim);
    if (loadout.reload_time <= 0 || fire_missile(&loadout,forward_aim)) return false;
    advance_missiles(&loadout,loadout.reload_time,0,forward_aim);
    if (loadout.missiles_used != 0 || !fire_missile(&loadout,forward_aim)) return false;
    Camera missile_view = {{0,6,-18},{1,0,0},{0,1,0},{0,0,1}};
    memset(depth,0,(size_t)WIDTH*HEIGHT*sizeof *depth);
    draw_missiles(missile_view,&loadout);
    int trail_pixels = 0;
    for (int i = 0; i < WIDTH*HEIGHT; i++)
        trail_pixels += depth[i] > 0 && pixels[i] == 0xffffa159;
    if (trail_pixels == 0) return false;

    Ship guided = {0};
    Camera side_view = flight_camera(&guided,0,pi/2,0);
    Vec side_aim = crosshair_target(&guided,side_view,0);
    if (!fire_missile(&guided,side_aim)) return false;
    Missile *steering = &guided.missiles[0];
    if (dot(unit(steering->velocity),side_view.forward) < 0.98f ||
        fabsf(unit(steering->velocity).z) > 0.25f) return false;
    float before_turn = steering->velocity.z;
    Vec new_aim = add(side_aim,(Vec){0,0,1000});
    advance_missiles(&guided,0.10f,0,new_aim);
    if (steering->velocity.z <= before_turn+20) return false;

    Ship encounter = {.encounter_seed = 19,.speed = 25};
    advance_enemies(&encounter,0.02f,0);
    if (encounter.enemies[ENEMY_SLOTS-1].remaining <= 0 ||
        encounter.encounter_timer > 3.10f) return false;
    encounter = (Ship){0};
    if (!fire_missile(&encounter,forward_aim)) return false;
    encounter.enemies[0] = (Enemy){.pos = {-2.85f,-0.52f,30}, .velocity = {0,0,-12}, .remaining = 10};
    encounter.missiles[1] = encounter.missiles[0];
    if (!advance_missiles(&encounter,0.032f,0,forward_aim) || encounter.shutdowns != 1 ||
        encounter.enemies[0].remaining > 0) return false;

    Radio radio = audio->radio;
    if (!radio.voice || radio.enabled || radio_sample(&radio,0,0.5f) != 0) return false;
    for (int i = 0; i < RADIO_LINES; i++)
        if (radio.lengths[i] < RADIO_RATE || radio.lengths[i] >= RADIO_SLOT) return false;
    radio.enabled = true;
    radio.next = AUDIO_RATE/4;
    uint64_t start = radio.next;
    if (radio_sample(&radio,start-1,0.5f) != 0 ||
        fabsf(radio_sample(&radio,start,0.5f)) < 0.02f) return false;
    uint64_t speech = start+RADIO_OPEN;
    float speech_energy = 0;
    for (unsigned i = 0; i < AUDIO_RATE/2; i++)
        speech_energy += fabsf(radio_sample(&radio,speech+i,0));
    if (speech_energy < 30) return false;
    uint64_t end = speech+radio.lengths[radio.clip]*RADIO_STEP+RADIO_CLOSE;
    if (fabsf(radio_sample(&radio,end-RADIO_CLOSE,0.5f)) < 0.02f) return false;
    if (radio_sample(&radio,end,0.5f) != 0 || radio.next <= end) return false;
    radio.enabled = false;
    if (radio_sample(&radio,radio.next,0.5f) != 0) return false;

    Camera solar_view = {.forward = unit(sun_direction)};
    solar_view.right = unit(cross((Vec){0,1,0},solar_view.forward));
    solar_view.up = cross(solar_view.forward,solar_view.right);
    memset(depth,0,(size_t)WIDTH*HEIGHT*sizeof *depth);
    for (int i = 0; i < WIDTH*HEIGHT; i++) pixels[i] = void_color;
    draw_sun(solar_view,0);
    int solar_center = (HEIGHT/2)*WIDTH+WIDTH/2;
    int limb = solar_center+(int)(focal*sun_radius*0.97f);
    int corona = solar_center+(int)(focal*sun_radius*1.15f);
    unsigned center_blue = pixels[solar_center]&255;
    unsigned limb_blue = pixels[limb]&255;
    if (depth[solar_center] <= 0 || depth[limb] <= 0 || center_blue < limb_blue+35 ||
        depth[corona] != 0 || pixels[corona] == void_color) return false;

    Camera planet_view = {{0,0,0},{1,0,0},{0,1,0},{0,0,1}};
    Body test_earth = {templates[EARTHLIKE],EARTHLIKE,0.2f,19,NULL};
    test_earth.planet.center = (Vec){0,0,460};
    test_earth.planet.radius = 210;
    uint32_t cloud_frames[2] = {0,0};
    for (int frame = 0; frame < 2; frame++) {
        memset(depth,0,(size_t)WIDTH*HEIGHT*sizeof *depth);
        for (int i = 0; i < WIDTH*HEIGHT; i++) pixels[i] = void_color;
        draw_sphere(planet_view,&test_earth,frame*8.0f,false);
        draw_sphere(planet_view,&test_earth,frame*8.0f,true);
        int atmosphere = 0;
        for (int i = 0; i < WIDTH*HEIGHT; i++) {
            if (depth[i] > 0) cloud_frames[frame] = cloud_frames[frame]*33u+pixels[i];
            else if (pixels[i] != void_color) atmosphere++;
        }
        if (atmosphere < 200) return false;
    }
    if (cloud_frames[0] == cloud_frames[1]) return false;

    const ChunkCoord home = {0,0,0};
    Chunk first = chunks[0];
    unsigned kinds = 0;
    for (size_t i = 0; i < body_count; i++) kinds |= 1u << bodies[i].type;
    if (kinds != (1u << EMPTY)-1) return false;

    loadout = (Ship){.pos = {CHUNK_SIZE*0.5f-1,0,0}, .forward = {1,0,0}, .right = {0,0,-1}, .speed = 125};
    if (!fire_missile(&loadout,forward_aim)) return false;
    float old_missile_x = loadout.missiles[0].pos.x;
    fly(&loadout,0,0,0,0,false,false,0.032f,0);
    if (origin.x != 1 || fabsf(loadout.pos.x-(-CHUNK_SIZE*0.5f+3)) > 0.01f ||
        loadout.missiles[0].pos.x != old_missile_x-CHUNK_SIZE) return false;
    for (int i = 0; i < CHUNK_COUNT; i++)
        if (!chunks[i].valid || llabs(chunks[i].coord.x-origin.x) > CHUNK_RADIUS ||
            llabs(chunks[i].coord.y-origin.y) > CHUNK_RADIUS ||
            llabs(chunks[i].coord.z-origin.z) > CHUNK_RADIUS) return false;

    origin = (ChunkCoord){INT64_C(4000000000000),-1234567,7654321};
    stream_chunks();
    update_bodies(9.0f);
    if (body_count == 0 || body_count > BODY_COUNT) return false;

    origin = home;
    stream_chunks();
    if (!same_chunk(first.coord,chunks[0].coord) || first.seed != chunks[0].seed ||
        first.type != chunks[0].type) return false;
    update_bodies(0);
    size_t moon = 0, meteorite = 0;
    const Body *starter_wreck = NULL;
    for (size_t i = 0; i < body_count; i++) {
        if (bodies[i].type == MOON_SYSTEM) moon = i+1;
        if (bodies[i].type == METEORITES) meteorite = i;
        if (bodies[i].type == DERELICT && length(bodies[i].planet.center) < 800)
            starter_wreck = &bodies[i];
    }
    if (moon == 0 || moon+1 >= body_count || bodies[moon].type != ROCKY ||
        bodies[moon+1].type != ROCKY) return false;
    Vec before = bodies[moon].planet.center;
    if (!starter_wreck) return false;
    Camera bow = wreck_pose(starter_wreck,false,0);
    Camera stern = wreck_pose(starter_wreck,true,0);
    if (wreck_distance(starter_wreck,model_point(bow,(Vec){0,0,65}),0) != 0 ||
        wreck_distance(starter_wreck,model_point(stern,(Vec){0,0,-53}),0) != 0 ||
        wreck_distance(starter_wreck,model_point(bow,(Vec){0,0,-12}),0) < 15)
        return false;
    update_bodies(2);
    if (length(sub(before,bodies[moon].planet.center)) < 10) return false;

    Vec target = bodies[meteorite].planet.center;
    float radius = bodies[meteorite].planet.radius*1.10f+0.58f;
    Ship covered = {.dogfight = true, .pos = add(target,(Vec){0,0,radius+20}),
                    .encounter_timer = 10};
    covered.hostile_shots[0] = (HostileShot){add(target,(Vec){0,0,-radius-10}),
                                              {0,0,(2*radius+40)/0.03f},1};
    if (advance_dogfight(&covered,0.03f,2) || covered.hit_flash != 0 ||
        covered.hostile_shots[0].remaining > 0) return false;

    Ship obstacle = {.dead = true};
    obstacle.enemies[0] = (Enemy){.pos = add(target,(Vec){0,0,-radius-24}),
                                .velocity = {0,0,100}, .remaining = 1};
    if (move_enemy(&obstacle,&obstacle.enemies[0],(Vec){0,0,radius+24},2) ||
        obstacle.enemies[0].remaining > 0 || !obstacle.enemy_blasts[0].active) return false;
    loadout = (Ship){0};
    loadout.missiles[0] = (Missile){add(target,(Vec){0,0,-radius-9}),
                                   {0,0,790},0,MISSILE_FLYING};
    if (!advance_missiles(&loadout,0.032f,2,target) ||
        loadout.missiles[0].state != MISSILE_IMPACT ||
        fabsf(length(sub(loadout.missiles[0].pos,target))-radius) > 0.03f) return false;

    Ship ship = {.pos = add(bodies[meteorite].planet.center,(Vec){0,0,1})};
    fly(&ship,0,0,0,0,false,false,1.0f/120,2);
    if (!ship.dead) return false;
    origin = home;
    stream_chunks();
    update_bodies(2);
    ship = (Ship){0};
    draw_frame(&ship,0,2,flight_camera(&ship,2,0,0));
    int distant_geometry = 0;
    for (int i = 0; i < WIDTH*HEIGHT; i++)
        distant_geometry += depth[i] > 0.00025f && depth[i] < 0.007f &&
            (pixels[i]&255) != ((pixels[i]>>16)&255);
    if (distant_geometry <= 100) return false;

    Vec approach = unit(portal_home);
    turn_ship(&ship,atan2f(approach.x,approach.z),asinf(approach.y),0);
    ship.shutdowns = 3;
    ship.rescued = 2;
    ship.missiles_used = 2;
    bool entered = false;
    for (int frame = 0; frame < 360; frame++) {
        float clock = frame/60.0f;
        fly(&ship,0,0,0,1,true,false,1.0f/60,clock);
        entered |= ship.transit > 0;
        if (red_dimension && ship.transit == 0) break;
    }
    Vec exit;
    if (!entered || !red_dimension || ship.transit > 0 || !portal_position(&exit) ||
        ship.dead || fabsf(length(sub(ship.pos,exit))-210) > 0.02f ||
        ship.missiles_used != 2 || ship.shutdowns != 3 || ship.rescued != 2) return false;
    draw_red_sky(flight_camera(&ship,6,0,0));
    if (((pixels[0]>>16)&255) <= ((pixels[0]>>8)&255)+12) return false;
    Ship saucer_view = {0};
    saucer_view.enemies[0] = (Enemy){.pos = {0,0,115}, .velocity = {0,0,40}, .remaining = 3, .phase = 0.2f};
    Camera sight = {{0,16,0},{1,0,0},{0,1,0},{0,0,1}};
    memset(depth,0,(size_t)WIDTH*HEIGHT*sizeof *depth);
    draw_enemies(sight,&saucer_view,6);
    int rim_pixels = 0;
    for (int i = 0; i < WIDTH*HEIGHT; i++)
        rim_pixels += depth[i] > 0 && pixels[i] == 0xff49c9a8;
    if (rim_pixels < 10) return false;

    turn_ship(&ship,pi,0,0);
    for (int frame = 0; frame < 240; frame++) {
        fly(&ship,0,0,0,1,true,false,1.0f/60,6+frame/60.0f);
        if (!red_dimension && ship.transit == 0) break;
    }
    return !ship.dead && !red_dimension && ship.transit == 0 &&
           ship.missiles_used == 2 && ship.shutdowns == 3 && ship.rescued == 2;
}

typedef struct { const char *name; int width, height; } Quality;
static const Quality qualities[] = {
    {"POTATO",480,270}, {"LOW",640,360}, {"HIGH",960,540}, {"ULTRA",1280,720}
};
enum { QUALITY_COUNT = sizeof qualities/sizeof qualities[0], DEFAULT_QUALITY = 2 };

static void set_quality(int quality)
{
    WIDTH = qualities[quality].width;
    HEIGHT = qualities[quality].height;
    focal = HEIGHT*(269.3333f/360);
}

static void set_menu_resolution(void)
{
    WIDTH = MENU_WIDTH;
    HEIGHT = MENU_HEIGHT;
    focal = HEIGHT*(269.3333f/360);
}

static SDL_Rect quality_button(int index)
{
    return (SDL_Rect){(104+index*110)*MENU_SCALE,174*MENU_SCALE,102*MENU_SCALE,46*MENU_SCALE};
}

static const SDL_Rect play_button = {250*MENU_SCALE,241*MENU_SCALE,140*MENU_SCALE,34*MENU_SCALE};
static const SDL_Rect quit_button = {250*MENU_SCALE,285*MENU_SCALE,140*MENU_SCALE,34*MENU_SCALE};

static const SDL_Rect mode_buttons[] = {
    {120*MENU_SCALE,197*MENU_SCALE,192*MENU_SCALE,40*MENU_SCALE},
    {328*MENU_SCALE,197*MENU_SCALE,192*MENU_SCALE,40*MENU_SCALE}
};

static void menu_label(SDL_Rect box, int y, int size, const char *text, uint32_t color)
{
    size *= MENU_SCALE;
    int width = ((int)strlen(text)*6-1)*size;
    hud_text(box.x+(box.w-width)/2,y,size,text,color);
}

static void menu_button(SDL_Rect box, bool active, bool hovered)
{
    uint32_t fill = active ? 0x102817 : hovered ? 0x0b1c10 : 0x060d08;
    uint32_t border = active ? 0xff66e888 : hovered ? 0xff3e9857 : 0xff204c2c;
    hud_shade(box.x,box.y,box.w,box.h,fill,0.94f);
    rect(box.x,box.y,box.w,MENU_SCALE,border);
    rect(box.x,box.y+box.h-MENU_SCALE,box.w,MENU_SCALE,border);
    rect(box.x,box.y,MENU_SCALE,box.h,border);
    rect(box.x+box.w-MENU_SCALE,box.y,MENU_SCALE,box.h,border);
}

static void draw_menu_chase(Camera cam, float time)
{
    float pass = floorf(time/3);
    float phase = time-pass*3;
    float direction = fmodf(pass,2) < 1 ? 1 : -1;
    Vec forward = unit((Vec){direction,-0.035f,0.25f});
    Vec right = unit(cross((Vec){0,1,0},forward));
    for (int i = 0; i < 5; i++) {
        float x = (-75+phase*355-i*43)*MENU_SCALE;
        if (direction < 0) x = WIDTH-x;
        if (x < -55*MENU_SCALE || x > WIDTH+55*MENU_SCALE) continue;
        float y = (129+7*sinf(phase*2-i*0.52f)+(i%2 ? 9 : -4))*MENU_SCALE;
        float z = 81+i*9;
        Camera pose = {{(x-WIDTH*0.5f)*z/focal,(HEIGHT*0.5f-y)*z/focal,z},
                       right,cross(forward,right),forward};
        if (i == 0) draw_spacefighter(cam,pose,-direction*0.23f,0.93f,time);
        else draw_enemy_fighter(cam,pose);
    }
}

static bool title_pixel(const char *title, int glyph_width, float x, float y)
{
    if (x < 0 || x >= glyph_width || y < 0 || y >= 7) return false;
    int col = (int)x, row = (int)y;
    return (hud_glyphs[(unsigned char)title[col/6]][row] & (16u >> (col%6))) != 0;
}

static void draw_menu_title(float time)
{
    static const char title[] = "STAR FRACTURE";
    enum { TITLE_GLYPH_WIDTH = (sizeof title-1)*6-1 };
    float phase = fmodf(time,3);
    float bounce = phase < 0.62f ? sinf(phase*pi/0.62f)*(1-phase/0.62f) : 0;
    float scale = (5.0f+0.78f*bounce)*MENU_SCALE;
    float tilt = -0.051f-0.020f*bounce;
    float cs = cosf(tilt), sn = sinf(tilt);
    float cx = WIDTH*0.5f, cy = (81-6*bounce)*MENU_SCALE;
    float span_x = scale*(TITLE_GLYPH_WIDTH*0.5f+2);
    float span_y = scale*(3.5f+TITLE_GLYPH_WIDTH*0.5f*fabsf(sn)+1);
    for (int y = (int)(cy-span_y); y <= (int)(cy+span_y); y++) {
        for (int x = (int)(cx-span_x); x <= (int)(cx+span_x); x++) {
            int coverage = 0;
            for (int sy = 0; sy < 2; sy++) {
                for (int sx = 0; sx < 2; sx++) {
                    float dx = x+0.25f+sx*0.5f-cx, dy = y+0.25f+sy*0.5f-cy;
                    coverage += title_pixel(title,TITLE_GLYPH_WIDTH,
                        TITLE_GLYPH_WIDTH*0.5f+(dx*cs+dy*sn)/scale,
                        3.5f+(-dx*sn+dy*cs)/scale);
                }
            }
            if (coverage) {
                int i = y*WIDTH+x;
                pixels[i] = mix_color(pixels[i],0x80ff9e,coverage*0.25f);
            }
        }
    }
}

static void draw_launch_menu(int selected, SDL_Point mouse, float time, int mode_choice)
{
    Camera sky = {{0,0,0},{1,0,0},{0,1,0},{0,0,1}};
    for (int i = 0; i < WIDTH*HEIGHT; i++) pixels[i] = 0xff000000;
    memset(depth,0,(size_t)WIDTH*HEIGHT*sizeof *depth);
    draw_stars(sky,time);
    for (int comet = 0; comet < 3; comet++) {
        float speed = 61+comet*13;
        float path = fmodf(time*speed+comet*111,WIDTH/MENU_SCALE+200);
        float head = path-95;
        float altitude = 17+comet*101+path*(comet%2 == 0 ? 0.13f : -0.07f);
        for (int tail = 56*MENU_SCALE; tail >= 0; tail--) {
            int x = (int)(head*MENU_SCALE)-tail;
            int y = (int)(altitude*MENU_SCALE-tail*(comet%2 == 0 ? 0.13f : -0.07f));
            if (x < 0 || x >= WIDTH || y < 0 || y >= HEIGHT) continue;
            float light = 1-tail/(57.0f*MENU_SCALE);
            int index = y*WIDTH+x;
            pixels[index] = mix_color(pixels[index],0xa6d7f8,light*light*0.87f);
        }
    }

    draw_menu_chase(sky,time);
    draw_menu_title(time);
    if (mode_choice >= 0) {
        const char *names[] = {"EXPLORE","DOGFIGHT (BETA)"};
        for (int i = 0; i < 2; i++) {
            SDL_Rect box = mode_buttons[i];
            menu_button(box,i == mode_choice,SDL_PointInRect(&mouse,&box));
            menu_label(box,box.y+13*MENU_SCALE,2,names[i],0xff9affb1);
        }
        menu_button(quit_button,false,SDL_PointInRect(&mouse,&quit_button));
        menu_label(quit_button,quit_button.y+10*MENU_SCALE,2,"BACK",0xff80ff9e);
        return;
    }
    for (int i = 0; i < QUALITY_COUNT; i++) {
        SDL_Rect box = quality_button(i);
        bool active = i == selected;
        menu_button(box,active,SDL_PointInRect(&mouse,&box));
        menu_label(box,box.y+8*MENU_SCALE,2,qualities[i].name,active ? 0xff8affaa : 0xff68ba77);
        char dimensions[16];
        snprintf(dimensions,sizeof dimensions,"%d X %d",qualities[i].width,qualities[i].height);
        menu_label(box,box.y+32*MENU_SCALE,1,dimensions,active ? 0xff70de89 : 0xff5d9668);
    }
    menu_button(play_button,true,SDL_PointInRect(&mouse,&play_button));
    if (SDL_PointInRect(&mouse,&play_button))
        rect(play_button.x+MENU_SCALE,play_button.y+MENU_SCALE,
             play_button.w-2*MENU_SCALE,play_button.h-2*MENU_SCALE,0xff174323);
    menu_label(play_button,play_button.y+10*MENU_SCALE,2,"PLAY",0xff9affb1);
    menu_button(quit_button,false,SDL_PointInRect(&mouse,&quit_button));
    menu_label(quit_button,quit_button.y+10*MENU_SCALE,2,"QUIT",0xff80ff9e);

}

static bool present_frame(SDL_Renderer *renderer, SDL_Texture *texture)
{
    if (SDL_UpdateTexture(texture,NULL,pixels,WIDTH*(int)sizeof *pixels) < 0 ||
        SDL_RenderClear(renderer) < 0 || SDL_RenderCopy(renderer,texture,NULL,NULL) < 0)
        return false;
    SDL_RenderPresent(renderer);
    return true;
}

static int launch_menu(SDL_Renderer *renderer, SDL_Texture *texture, int selected, bool *dogfight)
{
    SDL_Point mouse = {-1,-1};
    int mode_choice = -1;
    Uint64 start = SDL_GetPerformanceCounter();
    for (;;) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT) return -1;
            if (event.type == SDL_MOUSEMOTION)
                mouse = (SDL_Point){event.motion.x,event.motion.y};
            if (event.type == SDL_MOUSEBUTTONUP && event.button.button == SDL_BUTTON_LEFT) {
                mouse = (SDL_Point){event.button.x,event.button.y};
                if (mode_choice >= 0) {
                    for (int i = 0; i < 2; i++) {
                        if (!SDL_PointInRect(&mouse,&mode_buttons[i])) continue;
                        *dogfight = i == 1;
                        return selected;
                    }
                    if (SDL_PointInRect(&mouse,&quit_button)) mode_choice = -1;
                } else {
                    for (int i = 0; i < QUALITY_COUNT; i++) {
                        SDL_Rect box = quality_button(i);
                        if (SDL_PointInRect(&mouse,&box)) selected = i;
                    }
                    if (SDL_PointInRect(&mouse,&play_button)) mode_choice = 0;
                    if (SDL_PointInRect(&mouse,&quit_button)) return -1;
                }
            }
            if (event.type != SDL_KEYDOWN) continue;
            SDL_Keycode key = event.key.keysym.sym;
            if (event.key.repeat) continue;
            if (key == SDLK_RETURN || key == SDLK_KP_ENTER) {
                if (mode_choice >= 0) {
                    *dogfight = mode_choice == 1;
                    return selected;
                }
                mode_choice = 0;
            } else if (mode_choice >= 0) {
                if (key == SDLK_ESCAPE) mode_choice = -1;
                if (key == SDLK_LEFT) mode_choice = 0;
                if (key == SDLK_RIGHT) mode_choice = 1;
            } else {
                if (key == SDLK_LEFT) selected = (selected+QUALITY_COUNT-1)%QUALITY_COUNT;
                if (key == SDLK_RIGHT) selected = (selected+1)%QUALITY_COUNT;
            }
        }
        float time = (float)((double)(SDL_GetPerformanceCounter()-start)/SDL_GetPerformanceFrequency());
        draw_launch_menu(selected,mouse,time,mode_choice);
        if (!present_frame(renderer,texture)) return -2;
        SDL_Delay(8);
    }
}

static bool quality_smoke_test(void)
{
    set_menu_resolution();
    SDL_Point mouse = {-1,-1};
    draw_launch_menu(DEFAULT_QUALITY,mouse,0,-1);
    SDL_Rect default_button = quality_button(DEFAULT_QUALITY);
    if (pixels[default_button.y*WIDTH+default_button.x] != 0xff66e888) return false;
    draw_launch_menu(DEFAULT_QUALITY,mouse,0,1);
    SDL_Rect dogfight_button = mode_buttons[1];
    if (pixels[dogfight_button.y*WIDTH+dogfight_button.x] != 0xff66e888) return false;
    int back_k_x = quit_button.x+(quit_button.w-23*2*MENU_SCALE)/2+18*2*MENU_SCALE;
    int back_y = quit_button.y+10*MENU_SCALE;
    if (pixels[back_y*WIDTH+back_k_x] != 0xff80ff9e) return false;
    for (int mode = 0; mode < 2; mode++) {
        SDL_Event pending;
        while (SDL_PollEvent(&pending)) {}
        const SDL_Keycode choices[] = {SDLK_RETURN,mode ? SDLK_RIGHT : SDLK_LEFT,SDLK_RETURN};
        for (size_t i = 0; i < sizeof choices/sizeof choices[0]; i++) {
            SDL_Event event = {.key = {.type = SDL_KEYDOWN, .keysym.sym = choices[i]}};
            if (SDL_PushEvent(&event) != 1) return false;
        }
        bool dogfight = mode == 0;
        if (launch_menu(NULL,NULL,DEFAULT_QUALITY,&dogfight) != DEFAULT_QUALITY ||
            dogfight != (mode == 1)) return false;
    }
    for (int pass = 0; pass < 2; pass++) {
        draw_launch_menu(DEFAULT_QUALITY,mouse,pass*3+0.95f,-1);
        int flyby_pixels = 0;
        for (int i = 0; i < WIDTH*HEIGHT; i++) flyby_pixels += depth[i] > 0.008f;
        if (flyby_pixels < 25) return false;
    }
    Camera camera = {{0,0,0},{1,0,0},{0,1,0},{0,0,1}};
    for (int i = 0; i < QUALITY_COUNT; i++) {
        set_quality(i);
        if (WIDTH*HEIGHT > MAX_PIXELS || WIDTH*9 != HEIGHT*16) return false;
        // Potato ends with a partial sky block, which must stay within the frame.
        if (WIDTH*HEIGHT < MAX_PIXELS) pixels[WIDTH*HEIGHT] = 0x12345678;
        draw_red_sky(camera);
        if (WIDTH*HEIGHT < MAX_PIXELS && pixels[WIDTH*HEIGHT] != 0x12345678) return false;
    }
    set_quality(DEFAULT_QUALITY);
    return true;
}

static SDL_Texture *create_frame_texture(SDL_Renderer *renderer)
{
    if (SDL_RenderSetLogicalSize(renderer,WIDTH,HEIGHT) < 0) return NULL;
    return SDL_CreateTexture(renderer,SDL_PIXELFORMAT_ARGB8888,
                             SDL_TEXTUREACCESS_STREAMING,WIDTH,HEIGHT);
}

int main(int argc, char **argv)
{
    bool test = argc == 2 && strcmp(argv[1],"--smoke-test") == 0;
    init_space();
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) < 0) {
        fprintf(stderr,"SDL initialization failed: %s\n", SDL_GetError());
        return 1;
    }
    Audio audio = {0};
    if (!load_radio(&audio.radio))
        fprintf(stderr,"Cockpit radio unavailable: expected radio.wav beside the executable.\n");
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) == 0) {
        SDL_AudioSpec format = {.freq = AUDIO_RATE, .format = AUDIO_F32SYS,
                                .channels = 1, .samples = AUDIO_BLOCK};
        audio.device = SDL_OpenAudioDevice(NULL,0,&format,NULL,0);
        if (audio.device) SDL_PauseAudioDevice(audio.device,0);
    }
    SDL_Window *window = SDL_CreateWindow("Star Fracture",SDL_WINDOWPOS_CENTERED,
        SDL_WINDOWPOS_CENTERED,1280,720,SDL_WINDOW_RESIZABLE | (test ? SDL_WINDOW_HIDDEN : 0));
    SDL_Renderer *renderer = window ?
        SDL_CreateRenderer(window,-1,SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC) : NULL;
    if (window && !renderer) renderer = SDL_CreateRenderer(window,-1,SDL_RENDERER_SOFTWARE);
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY,"linear");
    SDL_Texture *texture = NULL;
    int result = renderer ? 0 : 1;
    if (!renderer) fprintf(stderr,"Display setup failed: %s\n",SDL_GetError());
    int chosen = DEFAULT_QUALITY;
    while (renderer) {
        bool dogfight = false;
        if (test) set_quality(DEFAULT_QUALITY);
        else set_menu_resolution();
        texture = create_frame_texture(renderer);
        if (!texture) {
            fprintf(stderr,"Display setup failed: %s\n",SDL_GetError());
            result = 1;
            break;
        }
        if (!test) {
            SDL_SetRelativeMouseMode(SDL_FALSE);
            SDL_SetWindowTitle(window,"Star Fracture");
            chosen = launch_menu(renderer,texture,chosen,&dogfight);
            if (chosen < 0) {
                if (chosen == -2) {
                    fprintf(stderr,"Menu rendering failed: %s\n",SDL_GetError());
                    result = 1;
                }
                break;
            }
            if (WIDTH != qualities[chosen].width || HEIGHT != qualities[chosen].height) {
                SDL_DestroyTexture(texture);
                set_quality(chosen);
                texture = create_frame_texture(renderer);
                if (!texture) {
                    fprintf(stderr,"Display setup failed: %s\n",SDL_GetError());
                    result = 1;
                    break;
                }
            }
        }
        set_dimension(false);
        origin = (ChunkCoord){0};
        stream_chunks();
        update_bodies(0);
        bool return_to_menu = false, autopilot = false;
        float armed_until = -1, pass_time = 0, stunt_time = 0;
        Vec pass_course = {0};
        Enemy *locked_enemy = NULL;
        Ship ship = new_flight(dogfight,(uint32_t)SDL_GetPerformanceCounter());
        ChaseMotion chase = {0};
        bool running = true;
        Uint64 previous = SDL_GetPerformanceCounter();
        float time = 0, next_title = 0, mouse_orbit = 0, elevation = 0;
        float fps_seconds = 0;
        int fps_frames = 0, fps = 0;
        if (!test) SDL_SetRelativeMouseMode(SDL_TRUE);
        update_title(window,&ship,&audio,time);
        while (running) {
            bool fire_pressed = false;
            SDL_Event event;
            while (SDL_PollEvent(&event)) {
                if (event.type == SDL_QUIT) {
                    running = false;
                    break;
                }
                if (event.type == SDL_MOUSEMOTION && SDL_GetRelativeMouseMode()) {
                    mouse_orbit = remainderf(mouse_orbit-event.motion.xrel*0.006f,2*pi);
                    elevation = clamp(elevation+event.motion.yrel*0.005f,-1.566f,0.934f);
                }
                if (event.type == SDL_MOUSEBUTTONDOWN) {
                    if (!SDL_GetRelativeMouseMode()) SDL_SetRelativeMouseMode(SDL_TRUE);
                    if (event.button.button == SDL_BUTTON_LEFT) fire_pressed = true;
                    if (event.button.button == SDL_BUTTON_RIGHT) reload_missiles(&ship);
                }
                if (event.type == SDL_KEYDOWN && !event.key.repeat) {
                    // when typing 67
                    if (dogfight) {
                        SDL_Scancode digit = event.key.keysym.scancode;
                        if (digit == SDL_SCANCODE_6 || digit == SDL_SCANCODE_KP_6) {
                            armed_until = time+1.5f;
                        } else {
                            if (time <= armed_until &&
                                (digit == SDL_SCANCODE_7 || digit == SDL_SCANCODE_KP_7))
                            {
                                autopilot = !autopilot;
                                pass_time = stunt_time = 0;
                                locked_enemy = NULL;
                            }
                            armed_until = -1;
                        }
                    }
                    if (event.key.keysym.sym == SDLK_ESCAPE) {
                        return_to_menu = true;
                        running = false;
                        break;
                    }
                    if (event.key.keysym.sym == SDLK_TAB)
                        SDL_SetRelativeMouseMode(SDL_GetRelativeMouseMode() ? SDL_FALSE : SDL_TRUE);
                    if (event.key.keysym.sym == SDLK_c) mouse_orbit = elevation = 0;
                    if (event.key.keysym.sym == SDLK_f && audio.radio.voice) {
                        audio.radio.enabled = !audio.radio.enabled;
                        if (audio.radio.enabled) audio.radio.next = audio.samples+AUDIO_RATE/4;
                        update_title(window,&ship,&audio,time);
                    }
                    if (event.key.keysym.sym == SDLK_r) {
                        autopilot = false;
                        locked_enemy = NULL;
                        ship = new_flight(dogfight,(uint32_t)SDL_GetPerformanceCounter());
                        set_dimension(false);
                        origin = (ChunkCoord){0};
                        stream_chunks();
                        mouse_orbit = elevation = 0;
                        chase = (ChaseMotion){0};
                        audio.restart = AUDIO_RATE/5;
                        audio.impact = audio.turbulence = 0;
                        audio.missile_launch = audio.missile_hit = 0;
                        audio.rescue = 0;
                    }
                }
            }
            if (!running) break;
            Uint64 now = SDL_GetPerformanceCounter();
            float frame_seconds = (float)((double)(now-previous)/SDL_GetPerformanceFrequency());
            float dt = fminf(0.035f,frame_seconds);
            previous = now;
            time += dt;
            const Uint8 *keys = SDL_GetKeyboardState(NULL);
            float steer = keys[SDL_GetScancodeFromKey(SDLK_d)]-keys[SDL_GetScancodeFromKey(SDLK_q)];
            float climb = keys[SDL_GetScancodeFromKey(SDLK_z)]-keys[SDL_GetScancodeFromKey(SDLK_s)];
            float roll = keys[SDL_GetScancodeFromKey(SDLK_a)]-keys[SDL_GetScancodeFromKey(SDLK_e)];
            bool boost = keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT];
            int throttle = (keys[SDL_SCANCODE_UP] || boost)-keys[SDL_SCANCODE_DOWN];
            bool brake = keys[SDL_SCANCODE_SPACE];
            if (autopilot && !ship.dead && ship.transit <= 0) {
                Camera pose = orientation(&ship);
                if (!locked_enemy || locked_enemy->remaining <= 0 ||
                    length(sub(locked_enemy->pos,ship.pos)) > 900)
                    locked_enemy = autopilot_enemy(&ship);
                Enemy *target = locked_enemy;
                Vec goal = pose.forward;
                float distance = 0;
                pass_time = fmaxf(0,pass_time-dt);
                if (target) {
                    Vec offset = sub(target->pos,ship.pos);
                    distance = length(offset);
                    float nose_on = dot(pose.forward,unit(offset));
                    float lead = nose_on > 0.6f ? fminf(0.26f,distance/950) : 0;
                    goal = unit(add(offset,mul(target->velocity,lead)));
                    if (pass_time == 0 && ship.speed >= 75 && nose_on > 0.62f)
                        target->pursuit_time += dt;
                    Vec closing = sub(mul(pose.forward,ship.speed),target->velocity);
                    float approach_speed = dot(unit(offset),closing);
                    if (pass_time == 0 && distance < 56 && approach_speed > 65) {
                        float side = dot(offset,pose.right) > 0 ? -1 : 1;
                        pass_course = unit(add(pose.forward,add(mul(pose.right,side),mul(pose.up,0.42f))));
                        pass_time = 0.43f;
                    }
                }
                if (pass_time > 0) goal = pass_course;
                float lookahead = 45+fabsf(ship.speed)*0.55f;
                goal = avoidance_course(ship.pos,lookahead,pose.forward,goal,time);
                float forward = dot(goal,pose.forward);
                float lateral = dot(goal,pose.right);
                if (forward < -0.65f && fabsf(lateral) < 0.35f && fabsf(ship.yaw_rate) > 0.2f)
                    lateral = copysignf(fabsf(lateral),ship.yaw_rate);
                float yaw = atan2f(lateral,forward);
                float pitch = asinf(clamp(dot(goal,pose.up),-1,1));
                steer = clamp(yaw*2.7f-ship.yaw_rate*0.25f,-1,1);
                climb = clamp(pitch*2.7f-ship.pitch_rate*0.25f,-1,1);
                roll = clamp(-0.65f*steer-2.5f*atan2f(pose.right.y,pose.up.y)-
                             0.25f*ship.roll_rate,-1,1);
                bool clear = enemy_route_clear(ship.pos,pose.forward,lookahead,time);
                brake = !clear && (ship.speed > 45 ||
                        !enemy_route_clear(ship.pos,pose.forward,24,time));
                bool reacquiring = target && pass_time == 0 && forward < 0.55f;
                if (reacquiring && ship.speed > 115) brake = true;
                throttle = brake ? 0 : 1;
                boost = !brake && clear &&
                        (!target || pass_time > 0 || (forward > 0.84f && distance > 150));
                if (!target && pass_time == 0 && clear && forward > 0.96f && ship.speed > 130) {
                    stunt_time += dt;
                    float beat = fmodf(stunt_time,7.2f);
                    if (beat < 3.2f) {
                        roll = 1;
                        climb = 0.44f;
                        steer = 0.18f;
                    } else {
                        climb = 1;
                        steer = -0.22f;
                        roll *= 0.45f;
                    }
                } else if (pass_time > 0 && clear) {
                    roll = clamp(roll+0.65f*steer,-1,1);
                }
            }
            bool was_dead = ship.dead;
            bool was_in_transit = ship.transit > 0;
            float previous_speed = ship.speed;
            fly(&ship,steer,climb,roll,throttle,boost,brake,dt,time);
            if (ship.transit <= 0) {
                if (ship.dogfight) {
                    if (advance_dogfight(&ship,dt,time)) audio.turbulence = AUDIO_RATE/2;
                } else advance_enemies(&ship,dt,time);
            }
            if (ship.dead && !was_dead) audio.impact = AUDIO_RATE/2;
            if (!ship.dogfight && advance_astronauts(&ship,dt,time)) audio.rescue = AUDIO_RATE/4;
            if (was_in_transit || ship.transit > 0) chase = (ChaseMotion){0};
            else if (!ship.dead && dt > 0) {
                float acceleration = (ship.speed-previous_speed)/dt;
                advance_chase_motion(&chase,&ship,ship.yaw_rate/max_yaw_rate,ship.pitch_rate/max_pitch_rate,acceleration,dt);
            }
            float widening = 0.045f*clamp(chase.offset.z/1.8f,0,1);
            focal = HEIGHT*(269.3333f/360)/(1+widening);
            Camera camera = chase_camera(&ship,time,mouse_orbit,elevation,chase.offset);
            if (ship.transit <= 0) {
                const Enemy *target = autopilot && !ship.dead && locked_enemy &&
                    locked_enemy->remaining > 0 ? locked_enemy : NULL;
                Vec aim = crosshair_target(&ship,camera,time);
                bool auto_fire = target && pass_time == 0 && autopilot_shot(&ship,target,time,&aim);
                if (autopilot && ship.missiles_used == MISSILE_CAPACITY) reload_missiles(&ship);
                if (advance_missiles(&ship,dt,time,aim)) audio.missile_hit = AUDIO_RATE/4;
                bool wants_fire = autopilot ? auto_fire :
                    fire_pressed || (SDL_GetMouseState(NULL,NULL)&SDL_BUTTON_LMASK);
                if (wants_fire &&
                    fire_missile(&ship,aim))
                    audio.missile_launch = AUDIO_RATE/7;
            }
            float flame = brake ? 0 : boost ? 1.35f :
                throttle > 0 ? 0.75f : fmaxf(0,ship.speed)/410;
            queue_audio(&audio,ship.dead ? 0 : flame);
            draw_frame(&ship,flame,time,camera);
            fps_seconds += frame_seconds;
            fps_frames++;
            if (fps_seconds >= 0.35f) {
                fps = (int)lroundf(fps_frames/fps_seconds);
                fps_frames = 0;
                fps_seconds = 0;
            }
            char label[32];
            if (fps > 0) snprintf(label,sizeof label,"%d FPS",fps);
            else snprintf(label,sizeof label,"-- FPS");
            int scale = HEIGHT >= 540 ? 2 : 1;
            int width = ((int)strlen(label)*6-1)*scale;
            hud_shade(WIDTH-width-19,9,width+10,7*scale+8,0x000000,0.70f);
            hud_text(WIDTH-width-14,13,scale,label,0xff80ff9e);
            if (!present_frame(renderer,texture)) {
                fprintf(stderr,"Rendering failed: %s\n", SDL_GetError());
                result = 1;
                break;
            }
            if (time >= next_title) {
                update_title(window,&ship,&audio,time);
                next_title = time+0.2f;
            }
            if (test) {
                result = smoke_test(&audio) && quality_smoke_test() ? 0 : 1;
                puts(result ? "Smoke test failed" : "Smoke test passed");
                break;
            }
            SDL_Delay(1);
        }
        if (!return_to_menu || test || result) break;
        if (audio.device) SDL_ClearQueuedAudio(audio.device);
        audio.radio.enabled = false;
        audio.engine_level = 0;
        audio.impact = audio.restart = audio.missile_launch = audio.missile_hit = audio.rescue = audio.turbulence = 0;
        SDL_DestroyTexture(texture);
        texture = NULL;
    }
    if (texture) SDL_DestroyTexture(texture);
    if (renderer) SDL_DestroyRenderer(renderer);
    if (window) SDL_DestroyWindow(window);
    if (audio.device) SDL_CloseAudioDevice(audio.device);
    if (audio.radio.voice) SDL_FreeWAV(audio.radio.voice);
    SDL_Quit();
    return result;
}
