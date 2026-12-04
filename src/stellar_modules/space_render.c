#include "internal.h"

typedef struct { Vec offset; float span; uint32_t color; } Star;
typedef struct { Vec direction; unsigned r, g, b; } SkyGrain;
enum { GALAXY_GRAINS = 1800, DEFAULT_GALAXIES = 3, RED_GALAXIES = 19 };
enum { MAP_WIDTH = 1024, MAP_HEIGHT = 512, MAP_SIZE = MAP_WIDTH*MAP_HEIGHT };
int WIDTH = 640, HEIGHT = 360;
float focal = 269.3333f;
const float near_plane = 0.35f;
const uint32_t void_color = 0xff030408;
const Vec sun_direction = {-0.42f,0.66f,-0.62f};
const float sun_radius = 0.17f;
static Star stars[STAR_COUNT];
static SkyGrain galaxy_grains[RED_GALAXIES][GALAXY_GRAINS];
static Vec meteor_mesh[LAT + 1][LON];
static uint32_t surface_maps[METEORITES][MAP_SIZE];
static uint8_t cloud_map[MAP_SIZE];
uint32_t pixels[MAX_PIXELS];
float depth[MAX_PIXELS];
static uint32_t rng = 0x31415926;

static float random01(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return (float)(rng >> 8) / 16777216.0f;
}

float terrain_roughness(int planet)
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

uint32_t shade(uint32_t color, float light)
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

float smoothstep(float x)
{
    x = clamp(x,0,1);
    return x*x*(3-2*x);
}

float terrain_noise(Vec p, float frequency)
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

uint32_t mix_color(uint32_t a, uint32_t b, float weight)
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

void init_space(void)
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

Vec camera_point(Camera c, Vec p)
{
    Vec delta = sub(p, c.eye);
    return (Vec){dot(delta, c.right), dot(delta, c.up), dot(delta, c.forward)};
}

Screen project(Vec p)
{
    float inv = 1.0f / p.z;
    return (Screen){WIDTH*0.5f + focal*p.x*inv, HEIGHT*0.5f - focal*p.y*inv, inv};
}

float edge(Screen a, Screen b, float x, float y)
{
    return (b.x-a.x)*(y-a.y) - (b.y-a.y)*(x-a.x);
}

static uint32_t texture_blend(uint32_t a, uint32_t b, unsigned weight);

static uint32_t sample_paint(const uint32_t *map, Vec local)
{
    float u = clamp((local.x+local.y*0.43f)*PAINT_TEXELS_PER_UNIT+
                    PAINT_MAP_SIZE*0.5f,0,PAINT_MAP_SIZE-1.001f);
    float v = clamp((local.z-local.y*0.31f)*PAINT_TEXELS_PER_UNIT+
                    PAINT_MAP_SIZE*0.5f,0,PAINT_MAP_SIZE-1.001f);
    int x = (int)u, y = (int)v, index = y*PAINT_MAP_SIZE+x;
    unsigned wx = (unsigned)((u-x)*256), wy = (unsigned)((v-y)*256);
    uint32_t top = texture_blend(map[index],map[index+1],wx);
    uint32_t bottom = texture_blend(map[index+PAINT_MAP_SIZE],map[index+PAINT_MAP_SIZE+1],wx);
    return texture_blend(top,bottom,wy);
}

static void raster(Screen a, Screen b, Screen c, uint32_t color, const float *light,
                   const Vec *local, const uint32_t *paint_map)
{
    float area = edge(a, b, c.x, c.y);
    if (fabsf(area) < 0.001f) return;
    float la = light ? light[0] : 0;
    float lb = light ? light[1] : 0;
    float lc = light ? light[2] : 0;
    Vec pa = {0}, pb = {0}, pc = {0};
    if (local) {
        pa = local[0];
        pb = local[1];
        pc = local[2];
    }
    if (area < 0) {
        Vec point = pb;
        pb = pc;
        pc = point;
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
    pa = mul(pa,a.inv_z);
    pb = mul(pb,b.inv_z);
    pc = mul(pc,c.inv_z);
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
                    uint32_t albedo = color;
                    if (paint_map) {
                        Vec p = mul(add(mul(pa,wa),add(mul(pb,wb),mul(pc,wc))),inv_area/z);
                        albedo = sample_paint(paint_map,p);
                    }
                    pixels[index] = light ?
                        shade(albedo,(wa*la+wb*lb+wc*lc)*inv_area/z) : albedo;
                }
            }
            wa -= c.y-b.y;
            wb -= a.y-c.y;
            wc -= b.y-a.y;
        }
    }
}

void triangle_painted(Camera cam, Vec a, Vec b, Vec c, uint32_t color, const float light[3],
                      const Vec local[3], const uint32_t *paint_map)
{
    Vec in[3] = {camera_point(cam, a), camera_point(cam, b), camera_point(cam, c)};
    Vec clipped[4], clipped_local[4];
    float clipped_light[4];
    int count = 0;
    for (int i = 0; i < 3; i++) {
        int next = (i+1)%3;
        Vec p = in[i], q = in[next];
        bool p_inside = p.z >= near_plane, q_inside = q.z >= near_plane;
        if (p_inside) {
            clipped[count] = p;
            if (light) clipped_light[count] = light[i];
            if (local) clipped_local[count] = local[i];
            count++;
        }
        if (p_inside != q_inside) {
            float t = (near_plane-p.z)/(q.z-p.z);
            clipped[count] = add(p,mul(sub(q,p),t));
            if (light) clipped_light[count] = approach(light[i],light[next],t);
            if (local) clipped_local[count] = add(local[i],mul(sub(local[next],local[i]),t));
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
        Vec face_local[3];
        if (local) {
            face_local[0] = clipped_local[0];
            face_local[1] = clipped_local[i];
            face_local[2] = clipped_local[i+1];
        }
        raster(project(clipped[0]),project(clipped[i]),project(clipped[i+1]),
               color,light ? face_light : NULL,local ? face_local : NULL,paint_map);
    }
}

void triangle_shaded(Camera cam, Vec a, Vec b, Vec c, uint32_t color, const float *light)
{
    triangle_painted(cam,a,b,c,color,light,NULL,NULL);
}

void triangle(Camera cam, Vec a, Vec b, Vec c, uint32_t color)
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

void draw_deep_sky(Camera cam, float time)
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

void draw_stars(Camera cam, float time)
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

void draw_sun(Camera cam, float time)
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

void draw_sphere(Camera cam, const Body *body, float time, bool halo)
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

bool world_visible(Vec view, float extent)
{
    return dot(view,view) <= (3550+extent)*(3550+extent) && view.z >= -extent &&
           fabsf(view.x) <= view.z*1.19f+extent*1.56f &&
           fabsf(view.y) <= view.z*0.67f+extent*1.21f;
}

float planet_draw_scale(PlanetAppearance *state, float distance, float time)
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

void draw_world(Camera cam, Vec observer, float time)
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
