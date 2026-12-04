#include "model_mesh.h"

void draw_explosion(Camera cam, Vec center, float age)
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

void draw_ship_crash(Camera cam, const Ship *ship)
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

void draw_enemy_fighter(Camera cam, Camera pose)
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

void draw_enemies(Camera cam, const Ship *ship, float time)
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
            draw_hostile_fighter(cam,pose,enemy->bank,time);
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

void draw_hostile_shots(Camera cam, const Ship *ship)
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

void draw_astronauts(Camera cam, const Ship *ship, float time)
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

void draw_missiles(Camera cam, const Ship *ship)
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
