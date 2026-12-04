#include "internal.h"

void draw_red_sky(Camera cam)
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
    rotate_axes(&jet.right,&jet.up,-0.26f*rush);
    Ship preview = {.jet_preset = ship->jet_preset};
    draw_player_jet(camera,jet,0.42f+0.25f*rush,ship->transit,&preview);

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

void draw_frame(const Ship *ship, float flame, float time, Camera cam)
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
    draw_player_jet(cam,pose,flame,time,ship);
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
    draw_visor_hud(ship,flame);
}
