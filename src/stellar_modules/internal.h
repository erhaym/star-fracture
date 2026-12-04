#ifndef STELLAR_INTERNAL_H
#define STELLAR_INTERNAL_H

#include <SDL.h>
#include "../vector.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GAME_TITLE "Stellar"

enum { MENU_SCALE = 2, MENU_WIDTH = 640*MENU_SCALE, MENU_HEIGHT = 360*MENU_SCALE,
       MAX_PIXELS = 1280*720,
       LAT = 18, LON = 32, STAR_COUNT = 1600 };

typedef struct { Vec eye, right, up, forward; } Camera;
typedef struct { Vec offset, velocity; } ChaseMotion;
typedef struct { float x, y, inv_z; } Screen;
typedef struct { Vec center; float radius; const char *name; uint32_t colors[4]; } Planet;
typedef enum {
    JET_MARBLE, JET_LIGHT_CAMO, JET_DARK_CAMO, JET_STEALTH_DELTA, JET_PRESET_COUNT
} JetPreset;

enum { SPEED_SAMPLES = 32 };
enum { MISSILE_CAPACITY = 12, MISSILE_SLOTS = 24 };
enum { MISSILE_FREE, MISSILE_FLYING, MISSILE_IMPACT };
typedef struct { Vec pos, velocity; float age; int state; } Missile;
enum { ENEMY_SLOTS = 8, DOGFIGHT_ENEMY_LIMIT = 4, HOSTILE_SHOT_SLOTS = 24 };
typedef struct {
    Vec pos, velocity;
    float remaining, phase, cooldown;
    Vec break_direction, heading;
    float break_time, bank;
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
    JetPreset jet_preset;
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

enum { ROCKY, RINGED, ICE, EARTHLIKE, MOON_SYSTEM, METEORITES, DERELICT, EMPTY };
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

typedef struct { Vec center, half; uint32_t color; } HangarPanel;

enum { AUDIO_RATE = 48000, AUDIO_BLOCK = 512 };
typedef struct {
    float phase, gain, frequency;
} EnemyEngineVoice;
typedef struct {
    SDL_AudioDeviceID device;
    bool muted;
    uint64_t samples;
    float engine_phase, engine_level;
    int impact, restart, missile_launch, missile_hit, rescue, turbulence;
    float turbulence_noise, exhaust_noise;
    EnemyEngineVoice enemy_engines[ENEMY_SLOTS];
    uint32_t noise;
} Audio;

typedef struct { const char *name; int width, height; } Quality;
enum { QUALITY_COUNT = 4, DEFAULT_QUALITY = 2 };

/* Space render */
float terrain_roughness(int planet);
uint32_t shade(uint32_t color, float light);
float smoothstep(float x);
uint32_t mix_color(uint32_t a, uint32_t b, float weight);
void init_space(void);
Vec camera_point(Camera c, Vec p);
Screen project(Vec p);
float edge(Screen a, Screen b, float x, float y);
void triangle_shaded(Camera cam, Vec a, Vec b, Vec c, uint32_t color, const float *light);
enum { PAINT_MAP_SIZE = 256, PAINT_TEXELS_PER_UNIT = 20 };
void triangle_painted(Camera cam, Vec a, Vec b, Vec c, uint32_t color, const float light[3],
                      const Vec local[3], const uint32_t *paint_map);
float terrain_noise(Vec p, float frequency);
void triangle(Camera cam, Vec a, Vec b, Vec c, uint32_t color);
void draw_deep_sky(Camera cam, float time);
void draw_stars(Camera cam, float time);
void draw_sun(Camera cam, float time);
void draw_sphere(Camera cam, const Body *body, float time, bool halo);
bool world_visible(Vec view, float extent);
float planet_draw_scale(PlanetAppearance *state, float distance, float time);
void draw_world(Camera cam, Vec observer, float time);
extern int WIDTH, HEIGHT;
extern float focal;
extern const float near_plane;
extern const uint32_t void_color;
extern const Vec sun_direction;
extern const float sun_radius;
extern uint32_t pixels[MAX_PIXELS];
extern float depth[MAX_PIXELS];

/* Flight */
Ship new_flight(bool dogfight, uint32_t seed);
Camera orientation(const Ship *ship);
void rotate_axes(Vec *first, Vec *second, float angle);
void turn_ship(Ship *ship, float yaw, float pitch, float roll);
void record_speed(Ship *ship, float dt);
void fly(Ship *ship, float steer, float climb, float roll, int throttle, bool boost,
                bool brake, float dt, float time);
void advance_chase_motion(ChaseMotion *motion, const Ship *ship,
                                 float steer, float climb, float acceleration, float dt);
extern const float chase_zoom_default, chase_zoom_min, chase_zoom_max;
float adjust_chase_zoom(float distance, float scroll);
Camera chase_camera(const Ship *ship, float time, float orbit, float elevation,
                    float zoom, Vec motion);
Camera flight_camera(const Ship *ship, float time, float orbit, float elevation);
Vec crosshair_target(const Ship *ship, Camera cam, float time);
extern const float pi;
extern const float max_yaw_rate, max_pitch_rate, max_roll_rate;
extern const float reload_seconds;
extern const float transit_duration;

/* World */
float fraction(uint64_t value);
bool same_chunk(ChunkCoord a, ChunkCoord b);
void stream_chunks(void);
void rebase(Vec *position);
bool portal_position(Vec *center);
void set_dimension(bool next);
void update_bodies(float time);
float surface_radius(const Body *body);
bool hangar_position(Vec *center);
float hangar_distance(Vec position, Vec *normal);
float wreck_distance(const Body *body, Vec position, float time);
float body_distance(const Body *body, Vec position, float time);
extern const Vec portal_home;
extern const float portal_radius;
extern bool red_dimension;
extern const Planet templates[];
extern Chunk chunks[CHUNK_COUNT];
extern ChunkCoord origin;
extern Body bodies[BODY_COUNT];
extern size_t body_count;
extern const HangarPanel hangar_shell[5];

/* Audio */
void toggle_audio_mute(Audio *audio);
void queue_audio(Audio *audio, float thrust, const Ship *ship, float dt);
bool engine_audio_smoke_test(void);

/* Models */
Vec model_point(Camera pose, Vec v);
void aircraft_emissive(Camera cam, Camera pose, Vec a, Vec b, Vec c, Vec d, uint32_t color);
void draw_spacefighter(Camera cam, Camera pose, float bank, float flame, float time);
void draw_player_jet(Camera cam, Camera pose, float flame, float time, const Ship *ship);
JetPreset load_jet_preset(const char *path);
bool save_jet_preset(const char *path, JetPreset preset);
Camera wreck_pose(const Body *body, bool stern, float time);
void wreck_box(Camera cam, Camera pose, Vec pos, Vec size, uint32_t color);
void draw_derelict(Camera cam, const Body *body, float time, bool detail);

/* Actors and effects */
void draw_explosion(Camera cam, Vec center, float age);
void draw_ship_crash(Camera cam, const Ship *ship);
void draw_enemy_fighter(Camera cam, Camera pose);
void draw_enemies(Camera cam, const Ship *ship, float time);
void draw_hostile_shots(Camera cam, const Ship *ship);
void draw_astronauts(Camera cam, const Ship *ship, float time);
void draw_missiles(Camera cam, const Ship *ship);

/* Combat */
bool fire_missile(Ship *ship, Vec aim);
void reload_missiles(Ship *ship);
bool missile_contact(Vec start, Vec direction, float distance, float time, Vec *hit);
int enemy_contact(const Ship *ship, Vec start, Vec direction, float maximum, Vec *hit);
bool move_enemy(Ship *ship, Enemy *enemy, Vec motion, float time);
void advance_enemies(Ship *ship, float dt, float time);
Vec hostile_fire_solution(Vec offset, Vec target_velocity);
bool advance_dogfight(Ship *ship, float dt, float time);
bool advance_astronauts(Ship *ship, float dt, float time);
bool advance_missiles(Ship *ship, float dt, float time, Vec aim);
extern const float hostile_shot_speed;

/* HUD */
void rect(int x, int y, int w, int h, uint32_t color);
void hud_text(int x, int y, int scale, const char *message, uint32_t color);
void center_text(int y, int scale, const char *message, uint32_t color);
void hud_shade(int x, int y, int w, int h, uint32_t color, float alpha);
int heading_degrees(float yaw);
void draw_artificial_horizon(int cx, int cy, const Ship *ship);
int speed_graph_y(float speed);
void draw_flight_hud(const Ship *ship, float flame);
void draw_visor_hud(const Ship *ship, float flame);
extern const unsigned char hud_glyphs[128][7];

/* Scene */
void draw_red_sky(Camera cam);
void draw_frame(const Ship *ship, float flame, float time, Camera cam);

/* Smoke */
bool smoke_test(void);

/* Menu */
void set_quality(int quality);
void set_menu_resolution(void);
bool present_frame(SDL_Renderer *renderer, SDL_Texture *texture);
int launch_menu(SDL_Renderer *renderer, SDL_Texture *texture, int selected, bool *dogfight, Audio *audio, JetPreset *preset, const char *path);
bool quality_smoke_test(void);
SDL_Texture *create_frame_texture(SDL_Renderer *renderer);
extern const Quality qualities[];

#endif
