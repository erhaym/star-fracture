#include "model_mesh.h"

Vec model_point(Camera pose, Vec v)
{
    return add(pose.eye,add(mul(pose.right,v.x),
               add(mul(pose.up,v.y),mul(pose.forward,v.z))));
}

static bool hostile_livery, stealth_livery;

static const uint32_t *fighter_paint_map;

static const uint32_t *camo_paint(JetPreset preset)
{
    if (preset != JET_LIGHT_CAMO && preset != JET_DARK_CAMO) return NULL;
    static uint32_t maps[2][PAINT_MAP_SIZE*PAINT_MAP_SIZE];
    static bool ready[2];
    const uint32_t palettes[][4] = {
        {0xdad7b8,0xb4ac8e,0x89917b,0x646e60},
        {0x667272,0x4b5553,0x334049,0x242b35}
    };
    int variant = preset == JET_DARK_CAMO;
    if (ready[variant]) return maps[variant];
    for (int y = 0; y < PAINT_MAP_SIZE; y++) {
        for (int x = 0; x < PAINT_MAP_SIZE; x++) {
            Vec p = {(x-PAINT_MAP_SIZE/2)/(float)PAINT_TEXELS_PER_UNIT,
                     3.75f,(y-PAINT_MAP_SIZE/2)/(float)PAINT_TEXELS_PER_UNIT};
            Vec warp = {terrain_noise(p,0.82f)-0.5f,0,
                        terrain_noise(add(p,(Vec){9,0,4}),0.91f)-0.5f};
            Vec q = add(p,mul(warp,1.08f));
            float field = 0.75f*terrain_noise(q,1.42f)+0.25f*terrain_noise(q,4.6f);
            const uint32_t *palette = palettes[variant];
            uint32_t color = mix_color(palette[0],palette[1],smoothstep((field-0.31f)/0.07f));
            color = mix_color(color,palette[2],smoothstep((field-0.46f)/0.07f));
            color = mix_color(color,palette[3],smoothstep((field-0.61f)/0.07f));
            float grain = 0.97f+0.07f*terrain_noise(p,12);
            maps[variant][y*PAINT_MAP_SIZE+x] = shade(color,grain);
        }
    }
    ready[variant] = true;
    return maps[variant];
}

static bool use_fighter_paint(uint32_t color)
{
    return fighter_paint_map && ((color >> 16)&255) >= 116;
}

static void mesh_face(Camera cam, Vec a, Vec b, Vec c, uint32_t color, const Vec *local)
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
    if (stealth_livery) light = fmaxf(light,0.55f);
    if (local) {
        float lighting = light*(0.72f+0.30f*((color >> 16)&255)/255.0f);
        const float levels[] = {lighting,lighting,lighting};
        triangle_painted(cam,a,b,c,color,levels,local,fighter_paint_map);
    } else {
        triangle(cam,a,b,c,shade(color,light));
    }
}

void ship_face(Camera cam, Vec a, Vec b, Vec c, uint32_t color)
{
    mesh_face(cam,a,b,c,color,NULL);
}

static uint32_t fighter_finish(uint32_t paint)
{
    if (!hostile_livery) return paint;
    if (paint == 0xd2d7d4) return 0xff8a36;
    float brightness = ((paint >> 16)&255)/255.0f;
    return mix_color(0x939fae,0xffffff,smoothstep(brightness));
}

void aircraft_quad(Camera cam, Camera pose, Vec a, Vec b, Vec c, Vec d, uint32_t color)
{
    color = fighter_finish(color);
    bool painted = use_fighter_paint(color);
    Vec first[] = {a,b,c}, second[] = {a,c,d};
    a = model_point(pose,a);
    b = model_point(pose,b);
    c = model_point(pose,c);
    d = model_point(pose,d);
    mesh_face(cam,a,b,c,color,painted ? first : NULL);
    mesh_face(cam,a,c,d,color,painted ? second : NULL);
}

void aircraft_panel(Camera cam, Camera pose, const Vec corners[4],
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

Vec aircraft_ring(Vec center, float rx, float ry, float angle)
{
    return add(center,(Vec){rx*cosf(angle),ry*sinf(angle),0});
}

typedef struct { float z, y, width, height; } FighterSection;
typedef struct { Vec point, local; float light; } FighterVertex;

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
    Vec local = {section.width*cs,section.y+section.height*sn,section.z};
    Vec point = model_point(pose,local);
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
    if (stealth_livery) light = fmaxf(light,0.52f);
    return (FighterVertex){point,local,light};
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
            if (stealth_livery)
                color = glass ? (i == 0 || i == sides-1 ? 0x4c5568 : 0x202c40)
                              : mix_color(0x242a38,0x596074,((color >> 16)&255)/255.0f);
            if (!glass) color = fighter_finish(color);
            float a[] = {rear[i].light,rear[i+1].light,front[i+1].light};
            float b[] = {rear[i].light,front[i+1].light,front[i].light};
            if (!glass && use_fighter_paint(color)) {
                Vec first[] = {rear[i].local,rear[i+1].local,front[i+1].local};
                Vec second[] = {rear[i].local,front[i+1].local,front[i].local};
                triangle_painted(cam,rear[i].point,rear[i+1].point,front[i+1].point,color,
                                 a,first,fighter_paint_map);
                triangle_painted(cam,rear[i].point,front[i+1].point,front[i].point,color,
                                 b,second,fighter_paint_map);
            } else {
                triangle_shaded(cam,rear[i].point,rear[i+1].point,front[i+1].point,color,a);
                triangle_shaded(cam,rear[i].point,front[i+1].point,front[i].point,color,b);
            }
        }
        memcpy(rear,front,(sides+1)*sizeof *rear);
    }
}

static const FighterSection fighter_hull[] = {
    {-5.28f,-0.045f,0.65f,0.60f}, {-4.68f,-0.025f,0.73f,0.64f},
    {-3.65f,-0.025f,0.98f,0.59f}, {-2.15f,-0.03f,1.11f,0.60f},
    {-0.42f,0,1.14f,0.63f}, {0.72f,0.02f,0.98f,0.63f},
    {1.86f,0.06f,0.74f,0.56f}, {2.79f,0.06f,0.63f,0.48f},
    {3.47f,0.04f,0.54f,0.41f}, {3.93f,0,0.46f,0.34f},
    {4.43f,-0.043f,0.43f,0.219f}, {4.93f,-0.084f,0.30f,0.132f},
    {5.36f,-0.11f,0.19f,0.069f}, {5.65f,-0.125f,0.09f,0.031f},
    {5.79f,-0.13f,0,0}
};

static const FighterSection delta_hull[] = {
    {-5.20f,-0.06f,1.42f,0.38f},{-3.85f,-0.04f,1.68f,0.50f},
    {-1.35f,0,1.43f,0.55f},{0.58f,0.02f,1.14f,0.43f},
    {2.35f,0.03f,0.78f,0.30f},{4.25f,0.01f,0.36f,0.15f},{5.97f,0,0,0}
};

static void draw_fighter_fuselage(Camera cam, Camera pose)
{
    draw_fighter_curve(cam,pose,fighter_hull,sizeof fighter_hull/sizeof fighter_hull[0],false);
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

void aircraft_emissive(Camera cam, Camera pose, Vec a, Vec b, Vec c, Vec d, uint32_t color)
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

typedef struct {
    Vec center, axis;
    float cross_radius, length, edge_slope;
    const FighterSection *hull;
    size_t sections;
} RcsPort;

static Vec rcs_surface(RcsPort port, float across, float along)
{
    Vec p = {port.center.x+across*fabsf(port.axis.y),
             port.center.y+across*fabsf(port.axis.x),port.center.z+along};
    if (port.hull) {
        size_t segment = 1;
        while (segment+1 < port.sections && port.hull[segment].z < p.z) segment++;
        FighterSection rear = port.hull[segment-1], front = port.hull[segment];
        float t = clamp((p.z-rear.z)/(front.z-rear.z),0,1);
        float middle = approach(rear.y,front.y,t);
        float width = approach(rear.width,front.width,t);
        float height = approach(rear.height,front.height,t);
        if (port.axis.x != 0) {
            float y = (p.y-middle)/height;
            p.x = port.axis.x*width*sqrtf(fmaxf(0,1-y*y));
        } else {
            float x = p.x/width;
            p.y = middle+port.axis.y*height*sqrtf(fmaxf(0,1-x*x));
        }
    } else {
        p = add(p,mul(port.axis,port.edge_slope*along));
    }
    // A tiny decal offset keeps the dark aperture above the airframe's depth.
    return add(p,mul(port.axis,0.008f));
}

static Vec rcs_rim(RcsPort port, float scale, float angle)
{
    return rcs_surface(port,port.cross_radius*scale*cosf(angle),port.length*scale*sinf(angle));
}

static void draw_rcs_port(Camera cam, Camera pose, RcsPort port,
                          float thrust, bool commanded, float time)
{
    bool firing = thrust > 0.03f;
    Vec aperture = model_point(pose,rcs_surface(port,0,0));
    Vec exhaust = sub(model_point(pose,port.axis),pose.eye);
    bool visible = dot(sub(cam.eye,aperture),exhaust) > 0;
    if (!visible && (!firing || !commanded)) return;
    float plume = 0.20f+thrust*(0.62f+0.07f*sinf(time*53+port.center.z));
    Vec tip = add(aperture,mul(exhaust,plume));
    uint32_t core = firing ? mix_color(0x0b121a,0xd4e7f2,thrust*0.86f) : 0xff0b121a;
    for (int face = 0; face < 10; face++) {
        float a = face*pi/5, b = (face+1)*pi/5;
        Vec rim_a = model_point(pose,rcs_rim(port,1,a));
        Vec rim_b = model_point(pose,rcs_rim(port,1,b));
        Vec mouth_a = model_point(pose,rcs_rim(port,0.70f,a));
        Vec mouth_b = model_point(pose,rcs_rim(port,0.70f,b));
        if (visible) {
            uint32_t edge = face < 5 ? 0xff3d4651 : 0xff242e39;
            triangle(cam,rim_a,rim_b,mouth_b,edge);
            triangle(cam,rim_a,mouth_b,mouth_a,edge);
            triangle(cam,mouth_a,mouth_b,aperture,core);
        }
        if (firing && commanded)
            triangle(cam,mouth_a,mouth_b,tip,face%2 ? 0xffe6e9ed : 0xffffffff);
    }
}

static void draw_rcs(Camera cam, Camera pose, const Ship *ship, float time)
{
    float yaw = ship ? ship->yaw_thrust : 0;
    float pitch = ship ? ship->pitch_thrust : 0;
    const FighterSection *hull = stealth_livery ? delta_hull : fighter_hull;
    size_t sections = stealth_livery ? sizeof delta_hull/sizeof delta_hull[0] :
                                       sizeof fighter_hull/sizeof fighter_hull[0];
    for (int side = -1; side <= 1; side += 2) {
        Vec lateral = {side,0,0};
        RcsPort nose_yaw = {{0,0.06f,2.95f},lateral,0.091f,0.20f,0,hull,sections};
        draw_rcs_port(cam,pose,nose_yaw,fmaxf(0,-side*yaw),ship && ship->yaw_commanded,time);
        // Place the sideways slots directly in the swept outer wing edge.
        RcsPort wing_yaw = {{side*(stealth_livery ? 4.68f : 4.44f),
                             stealth_livery ? 0.02f : 0.04f,stealth_livery ? -3.64f : -1.45f},
                            lateral,0.051f,0.20f,stealth_livery ? 0.40f : 0.158f,NULL,0};
        draw_rcs_port(cam,pose,wing_yaw,fmaxf(0,side*yaw),ship && ship->yaw_commanded,time);

        Vec vertical = {0,side,0};
        RcsPort nose_pitch = {{0,0,stealth_livery ? 4.70f : 4.19f},vertical,
                              0.12f,0.19f,0,hull,sections};
        draw_rcs_port(cam,pose,nose_pitch,fmaxf(0,-side*pitch),ship && ship->pitch_commanded,time);
        float wing_y = stealth_livery ? 0.02f+side*0.095f : 0.069f+side*0.070f;
        for (int wing = -1; wing <= 1; wing += 2) {
            RcsPort wing_pitch = {{wing*(stealth_livery ? 3.48f : 2.15f),wing_y,
                                  stealth_livery ? -2.0f : -1.7f},
                                 vertical,0.12f,0.20f,0,NULL,0};
            draw_rcs_port(cam,pose,wing_pitch,0.5f*fmaxf(0,side*pitch),
                          ship && ship->pitch_commanded,time);
        }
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

void draw_spacefighter(Camera cam, Camera pose, float bank, float flame, float time)
{
    rotate_axes(&pose.right,&pose.up,bank);
    draw_fighter(cam,pose,bank,flame,time,NULL);
}

static void draw_delta_exhaust(Camera cam, Camera pose, float x, float flame, float time)
{
    Vec base[] = {{x-0.64f,0.13f,-4.76f},{x+0.64f,0.13f,-4.76f},
                  {x+0.62f,-0.36f,-4.76f},{x-0.62f,-0.36f,-4.76f}};
    Vec lip[] = {{x-0.51f,0.07f,-5.61f},{x+0.51f,0.07f,-5.61f},
                 {x+0.47f,-0.26f,-5.61f},{x-0.47f,-0.26f,-5.61f}};
    for (int i = 0; i < 4; i++) {
        int next = (i+1)%4;
        aircraft_quad(cam,pose,base[i],base[next],lip[next],lip[i],i%2 ? 0x41495a : 0x62697b);
    }
    aircraft_emissive(cam,pose,lip[0],lip[1],lip[2],lip[3],
                      flame > 0.04f ? 0xffaad8ff : 0xff111927);
    if (flame <= 0.04f) return;
    Vec tip = model_point(pose,(Vec){x,-0.10f,-5.61f-flame*(1.9f+0.22f*sinf(time*72+x))});
    for (int i = 0; i < 4; i++)
        triangle(cam,model_point(pose,lip[i]),model_point(pose,lip[(i+1)%4]),tip,
                 i%2 ? 0xff4b93cc : 0xff7ac2ef);
    fighter_exhaust_glow(cam,model_point(pose,(Vec){x,-0.10f,-5.70f}),flame);
}

static void draw_stealth_delta(Camera cam, Camera pose, float flame, float time, const Ship *ship)
{
    static const FighterSection canopy[] = {
        {0.26f,0.36f,0.09f,0.015f},{0.99f,0.39f,0.53f,0.21f},
        {2.48f,0.31f,0.42f,0.28f},{3.74f,0.19f,0.22f,0.10f},{4.45f,0.13f,0,0}
    };
    draw_fighter_curve(cam,pose,delta_hull,sizeof delta_hull/sizeof delta_hull[0],false);
    draw_fighter_curve(cam,pose,canopy,sizeof canopy/sizeof canopy[0],true);
    for (int side = -1; side <= 1; side += 2) {
        const Vec wing[] = {
            {side*0.68f,0.02f,2.50f},{side*4.86f,0.02f,-3.18f},
            {side*4.38f,0.02f,-4.38f},{side*1.41f,0.02f,-4.98f}
        };
        const Vec control[] = {
            {side*4.30f,0.02f,-4.04f},{side*1.50f,0.02f,-4.67f},
            {side*1.48f,0.02f+ship->elevator*0.30f,-5.10f},
            {side*4.14f,0.02f+ship->aileron*side*0.2f,-4.68f}
        };
        const Vec root[] = {
            {side*0.57f,0.39f,1.52f},{side*3.48f,0.12f,-2.61f},
            {side*3.36f,0.12f,-3.58f},{side*0.94f,0.44f,-4.05f}
        };
        aircraft_panel(cam,pose,wing,(Vec){0,0.095f,0},0x363c4d);
        aircraft_panel(cam,pose,control,(Vec){0,0.065f,0},0x484f61);
        aircraft_quad(cam,pose,root[0],root[1],root[2],root[3],0x51586b);
        for (int i = 0; i < 3; i++) {
            float x = side*(2.67f+i*0.35f), z = -2.25f-i*0.48f;
            aircraft_quad(cam,pose,(Vec){x,0.118f,z},(Vec){x+side*0.25f,0.118f,z-0.10f},
                          (Vec){x+side*0.24f,0.118f,z-0.17f},(Vec){x,0.118f,z-0.08f},0x20283a);
        }
        aircraft_emissive(cam,pose,(Vec){side*3.7f,0.119f,-3.45f},
            (Vec){side*4.23f,0.119f,-3.56f},(Vec){side*4.17f,0.119f,-3.72f},
            (Vec){side*3.64f,0.119f,-3.61f},0xff9a454c);
        draw_delta_exhaust(cam,pose,side*0.75f,flame,time);
    }
    draw_rcs(cam,pose,ship,time);
}

void draw_player_jet(Camera cam, Camera pose, float flame, float time, const Ship *ship)
{
    if (ship->jet_preset == JET_STEALTH_DELTA) {
        stealth_livery = true;
        draw_stealth_delta(cam,pose,flame,time,ship);
        stealth_livery = false;
    } else {
        fighter_paint_map = camo_paint(ship->jet_preset);
        draw_fighter(cam,pose,ship->aileron,flame,time,ship);
        fighter_paint_map = NULL;
    }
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

Camera wreck_pose(const Body *body, bool stern, float time)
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

void wreck_box(Camera cam, Camera pose, Vec pos, Vec size, uint32_t color)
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

void draw_derelict(Camera cam, const Body *body, float time, bool detail)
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

void draw_hostile_fighter(Camera cam, Camera pose, float bank, float time)
{
    hostile_livery = true;
    draw_spacefighter(cam,pose,bank,0.75f,time);
    hostile_livery = false;
}
