#include "stellar_modules/internal.h"

static void update_title(SDL_Window *window, const Ship *ship, float time)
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
             GAME_TITLE "  |  %s%s%s  |  %+.0f u/s  |  %s  |  Z S pitch / Q D yaw / A E roll / Shift boost / R reset",
             ship->dogfight ? "Dogfight (Beta)  |  " : "",
             red_dimension ? "Red dimension" : "Default dimension",navigation,
             ship->speed,target);
    SDL_SetWindowTitle(window,title);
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
        float zoom = chase_zoom_default, zoom_target = chase_zoom_default;
        float fps_seconds = 0;
        int fps_frames = 0, fps = 0;
        if (!test) SDL_SetRelativeMouseMode(SDL_TRUE);
        update_title(window,&ship,time);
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
                if (event.type == SDL_MOUSEWHEEL) {
                    float scroll = event.wheel.y;
#if SDL_VERSION_ATLEAST(2,0,18)
                    scroll = event.wheel.preciseY;
#endif
                    if (event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED) scroll = -scroll;
                    zoom_target = adjust_chase_zoom(zoom_target,scroll);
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
                    if (event.key.keysym.sym == SDLK_c) {
                        mouse_orbit = elevation = 0;
                        zoom_target = chase_zoom_default;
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
                        memset(audio.enemy_engines,0,sizeof audio.enemy_engines);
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
            zoom = approach(zoom,zoom_target,1-expf(-14*dt));
            Camera camera = chase_camera(&ship,time,mouse_orbit,elevation,zoom,chase.offset);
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
            queue_audio(&audio,ship.dead ? 0 : flame,&ship,dt);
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
                update_title(window,&ship,time);
                next_title = time+0.2f;
            }
            if (test) {
                result = smoke_test() && quality_smoke_test() && engine_audio_smoke_test() ? 0 : 1;
                puts(result ? "Smoke test failed" : "Smoke test passed");
                break;
            }
            SDL_Delay(1);
        }
        if (!return_to_menu || test || result) break;
        if (audio.device) SDL_ClearQueuedAudio(audio.device);
        audio.engine_level = 0;
        memset(audio.enemy_engines,0,sizeof audio.enemy_engines);
        audio.impact = audio.restart = audio.missile_launch = audio.missile_hit = audio.rescue = audio.turbulence = 0;
        SDL_DestroyTexture(texture);
        texture = NULL;
    }
    if (texture) SDL_DestroyTexture(texture);
    if (renderer) SDL_DestroyRenderer(renderer);
    if (window) SDL_DestroyWindow(window);
    if (audio.device) SDL_CloseAudioDevice(audio.device);
    SDL_Quit();
    return result;
}
