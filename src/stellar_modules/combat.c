#include "internal.h"

static Vec missile_launcher(const Ship *ship)
{
    float side = ship->missiles_used%2 ? 2.85f : -2.85f;
    return model_point(orientation(ship),(Vec){side,-0.52f,1.65f});
}

bool fire_missile(Ship *ship, Vec aim)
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

void reload_missiles(Ship *ship)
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

bool missile_contact(Vec start, Vec direction, float distance, float time, Vec *hit)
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

int enemy_contact(const Ship *ship, Vec start, Vec direction, float maximum, Vec *hit)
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

bool move_enemy(Ship *ship, Enemy *enemy, Vec motion, float time)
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

void advance_enemies(Ship *ship, float dt, float time)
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

const float hostile_shot_speed = 800;

Vec hostile_fire_solution(Vec offset, Vec target_velocity)
{
    float closing = hostile_shot_speed*hostile_shot_speed-dot(target_velocity,target_velocity);
    float along = dot(offset,target_velocity);
    float intercept = (along+sqrtf(along*along+closing*dot(offset,offset)))/closing;
    return unit(add(offset,mul(target_velocity,intercept)));
}

bool enemy_route_clear(Vec position, Vec direction, float lookahead, float time)
{
    for (int step = 1; step <= 2; step++) {
        Vec point = add(position,mul(direction,lookahead*step*0.5f));
        if (hangar_distance(point,NULL) < 22 || !clear_rescue_space(point,time,25))
            return false;
    }
    return true;
}

Vec avoidance_course(Vec position, float lookahead, Vec heading, Vec goal, float time)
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

Enemy *autopilot_enemy(Ship *ship)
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

bool autopilot_shot(const Ship *ship, const Enemy *target, float time, Vec *aim)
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

bool advance_dogfight(Ship *ship, float dt, float time)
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

bool advance_astronauts(Ship *ship, float dt, float time)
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

bool advance_missiles(Ship *ship, float dt, float time, Vec aim)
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
