#include "internal.h"

bool smoke_test(const Audio *audio)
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
