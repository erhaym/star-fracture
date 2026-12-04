#include "internal.h"

const Vec portal_home = {-410,-150,1070};
const float portal_radius = 66;
bool red_dimension;

const Planet templates[] = {
    {{0,0,0},1,"Rocky planet",{0x596378,0x697d91,0x889191,0x9b8585}},
    {{0,0,0},1,"Ringed planet",{0x825c43,0x996c49,0xaf8157,0xc49970}},
    {{0,0,0},1,"Ice world",{0x293d66,0x4c779b,0x77b5c5,0xc0e1e3}},
    {{0,0,0},1,"Earth-like planet",{0x235983,0x386f51,0x8b8055,0xc6d3d5}},
    {{0,0,0},1,"Moon system",{0x285995,0x4584c7,0x15376d,0x78aedb}},
    {{0,0,0},1,"Meteorite",{0x6a615b,0x85756b,0x544e50,0x9a8673}},
    {{0,0,0},1,"Derelict freighter",{0}},
};
Chunk chunks[CHUNK_COUNT];

ChunkCoord origin;
Body bodies[BODY_COUNT];
size_t body_count;

static uint64_t mix(uint64_t value)
{
    value = (value^(value >> 30))*UINT64_C(0xbf58476d1ce4e5b9);
    value = (value^(value >> 27))*UINT64_C(0x94d049bb133111eb);
    return value^(value >> 31);
}

float fraction(uint64_t value)
{
    return (float)(mix(value) >> 40)/16777216.0f;
}

bool same_chunk(ChunkCoord a, ChunkCoord b)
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

void stream_chunks(void)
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

void rebase(Vec *position)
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

bool portal_position(Vec *center)
{
    if (origin.x < -3 || origin.x > 3 || origin.y < -3 || origin.y > 3 ||
        origin.z < -3 || origin.z > 3) return false;
    *center = sub(portal_home,(Vec){origin.x*CHUNK_SIZE,origin.y*CHUNK_SIZE,
                                  origin.z*CHUNK_SIZE});
    return true;
}

void set_dimension(bool next)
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

void update_bodies(float time)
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

float surface_radius(const Body *body)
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

const HangarPanel hangar_shell[] = {
    {{-52,1,13},{3,29,60},0x303d4b}, {{52,1,13},{3,29,60},0x303d4b},
    {{0,-29,13},{55,3,60},0x253340}, {{0,31,13},{55,3,60},0x273440},
    {{0,1,-49},{55,32,2},0x1d2934}
};

bool hangar_position(Vec *center)
{
    if (red_dimension || origin.x < -1 || origin.x > 1 || origin.y < -1 ||
        origin.y > 1 || origin.z < -1 || origin.z > 1) return false;
    *center = (Vec){-origin.x*CHUNK_SIZE,-origin.y*CHUNK_SIZE,-origin.z*CHUNK_SIZE};
    return true;
}

float hangar_distance(Vec position, Vec *normal)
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

float wreck_distance(const Body *body, Vec position, float time)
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

float body_distance(const Body *body, Vec position, float time)
{
    float radial = length(sub(position,body->planet.center));
    if (body->type != DERELICT) return radial-surface_radius(body);
    if (radial > body->planet.radius*1.35f+40) return radial-body->planet.radius;
    return wreck_distance(body,position,time);
}
