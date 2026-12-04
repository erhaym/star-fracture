#include "internal.h"

const float pi = 3.14159265359f;
const float max_yaw_rate = 1.52f, max_pitch_rate = 1.30f, max_roll_rate = 2.35f;
static const float boost_acceleration = 245.0f;
const float reload_seconds = 1.1f;
const float transit_duration = 1.65f;

Ship new_flight(bool dogfight, uint32_t seed)
{
    return (Ship){.dogfight = dogfight, .encounter_seed = seed,
                  .encounter_timer = dogfight ? 5.0f : 0};
}

Camera orientation(const Ship *ship)
{
    if (dot(ship->forward,ship->forward) == 0)
        return (Camera){ship->pos,{1,0,0},{0,1,0},{0,0,1}};
    return (Camera){ship->pos,ship->right,cross(ship->forward,ship->right),ship->forward};
}

void rotate_axes(Vec *first, Vec *second, float angle)
{
    float cosine = cosf(angle), sine = sinf(angle);
    Vec original = *first;
    *first = add(mul(original,cosine),mul(*second,sine));
    *second = sub(mul(*second,cosine),mul(original,sine));
}

void turn_ship(Ship *ship, float yaw, float pitch, float roll)
{
    Camera pose = orientation(ship);
    rotate_axes(&pose.forward,&pose.right,yaw);
    rotate_axes(&pose.forward,&pose.up,pitch);
    rotate_axes(&pose.right,&pose.up,roll);
    ship->forward = unit(pose.forward);
    ship->right = unit(cross(pose.up,ship->forward));
}

void record_speed(Ship *ship, float dt)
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

void fly(Ship *ship, float steer, float climb, float roll, int throttle, bool boost,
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

void advance_chase_motion(ChaseMotion *motion, const Ship *ship,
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

const float chase_zoom_default = 18.5f, chase_zoom_min = 11.0f, chase_zoom_max = 34.0f;

float adjust_chase_zoom(float distance, float scroll)
{
    return clamp(distance-scroll*2.0f,chase_zoom_min,chase_zoom_max);
}

static bool camera_clear(Vec eye, float time)
{
    if (hangar_distance(eye,NULL) < 2) return false;
    for (size_t i = 0; i < body_count; i++)
        if (body_distance(&bodies[i],eye,time) < 2) return false;
    return true;
}

Camera chase_camera(const Ship *ship, float time, float orbit, float elevation,
                    float zoom, Vec motion)
{
    Camera pose = orientation(ship);
    Camera cam = pose;
    float angle = clamp(0.316f+elevation,-1.25f,1.25f);
    float chase_distance = clamp(zoom,chase_zoom_min,chase_zoom_max)+motion.z;
    float horizontal = chase_distance*cosf(angle);
    Vec around = add(mul(pose.forward,-horizontal*cosf(orbit)),
                     mul(pose.right,horizontal*sinf(orbit)));
    Vec camera_offset = add(around,mul(pose.up,chase_distance*sinf(angle)));
    camera_offset = add(camera_offset,add(mul(pose.right,motion.x),mul(pose.up,motion.y)));
    Vec direction = unit(camera_offset);
    float radius = clamp(length(camera_offset),chase_zoom_min,chase_zoom_max);
    cam.eye = add(pose.eye,mul(direction,radius));
    while (radius > chase_zoom_min && !camera_clear(cam.eye,time)) {
        radius = fmaxf(chase_zoom_min,radius*0.5f);
        cam.eye = add(pose.eye,mul(direction,radius));
    }
    if (radius == chase_zoom_min && !camera_clear(cam.eye,time)) {
        const Vec alternatives[] = {pose.right,mul(pose.right,-1),pose.up,mul(pose.up,-1),
                                    pose.forward,mul(pose.forward,-1)};
        float alignment = -2;
        for (size_t i = 0; i < sizeof alternatives/sizeof alternatives[0]; i++) {
            Vec offset = unit(add(direction,mul(alternatives[i],1.4f)));
            Vec eye = add(pose.eye,mul(offset,radius));
            float score = dot(offset,direction);
            if (score > alignment && camera_clear(eye,time)) {
                cam.eye = eye;
                alignment = score;
            }
        }
    }
    Vec focus = add(pose.eye,add(mul(pose.forward,2.0f),mul(pose.up,3.8f)));
    cam.forward = unit(sub(focus,cam.eye));
    Vec camera_up = add(pose.up,mul(pose.right,motion.x*0.026f));
    cam.right = unit(cross(camera_up,cam.forward));
    cam.up = cross(cam.forward,cam.right);
    return cam;
}

Camera flight_camera(const Ship *ship, float time, float orbit, float elevation)
{
    return chase_camera(ship,time,orbit,elevation,chase_zoom_default,(Vec){0});
}

Vec crosshair_target(const Ship *ship, Camera cam, float time)
{
    const float range = 3000;
    Vec target;
    bool hit_body = missile_contact(cam.eye,cam.forward,range,time,&target);
    float limit = hit_body ? length(sub(target,cam.eye)) : range;
    if (enemy_contact(ship,cam.eye,cam.forward,limit,&target) >= 0 || hit_body) return target;
    return add(cam.eye,mul(cam.forward,range));
}
