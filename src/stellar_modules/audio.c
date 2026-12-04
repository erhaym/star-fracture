#include "internal.h"

typedef struct { float gain, frequency; } EngineTarget;

static EngineTarget enemy_engine_target(const Enemy *enemy, Vec listener, Vec listener_velocity)
{
    Vec offset = sub(enemy->pos,listener);
    float distance = length(offset);
    if (enemy->remaining <= 0 || distance >= 640) return (EngineTarget){0};
    float speed = length(enemy->velocity);
    float radial_speed = dot(sub(enemy->velocity,listener_velocity),unit(offset));
    const float sound_speed = 520;
    float doppler = sound_speed/(sound_speed+clamp(radial_speed,-205,300));
    float load = clamp(speed/310,0,1);
    float falloff = distance/98;
    float range_fade = 1-smoothstep((distance-450)/190);
    return (EngineTarget){(0.13f+0.20f*load)*range_fade/(1+falloff*falloff),
                          (68+82*load)*doppler};
}

static void synthesize(Audio *audio, float out[AUDIO_BLOCK], float thrust,
                       const EngineTarget targets[ENEMY_SLOTS])
{
    const float effects_gain = 0.45f;
    const float master_gain = 0.60f;
    for (int i = 0; i < AUDIO_BLOCK; i++, audio->samples++) {
        float t = (float)(audio->samples % (AUDIO_RATE*96u))/AUDIO_RATE;
        audio->noise = audio->noise*1664525u+1013904223u;
        float noise = (float)(audio->noise >> 16)/32768.0f-1;
        float ambient = (0.014f+0.006f*sinf(2*pi*t/12))*sinf(2*pi*43*t)
                        + 0.008f*sinf(2*pi*67*t);
        audio->engine_level = approach(audio->engine_level,thrust,0.0012f);
        audio->engine_phase += 2*pi*(45+55*audio->engine_level)/AUDIO_RATE;
        if (audio->engine_phase >= 2*pi) audio->engine_phase -= 2*pi;
        float effects = audio->engine_level*(0.046f*sinf(audio->engine_phase) +
                        0.017f*sinf(audio->engine_phase*3) + 0.010f*noise);

        audio->exhaust_noise = approach(audio->exhaust_noise,noise,0.12f);
        float enemies = 0;
        for (int engine = 0; engine < ENEMY_SLOTS; engine++) {
            EnemyEngineVoice *voice = &audio->enemy_engines[engine];
            EngineTarget target = targets[engine];
            voice->gain = approach(voice->gain,target.gain,0.00055f);
            if (voice->gain < 0.0001f && target.gain == 0) {
                *voice = (EnemyEngineVoice){0};
                continue;
            }
            if (target.frequency > 0)
                voice->frequency = voice->frequency > 0
                    ? approach(voice->frequency,target.frequency,0.0012f) : target.frequency;
            voice->phase += 2*pi*voice->frequency/AUDIO_RATE;
            if (voice->phase >= 2*pi) voice->phase -= 2*pi;
            float turbine = 0.47f*sinf(voice->phase)+0.23f*sinf(3*voice->phase)+
                            0.13f*sinf(7*voice->phase)+0.40f*audio->exhaust_noise;
            enemies += voice->gain*turbine;
        }
        effects += enemies/(1+0.9f*fabsf(enemies));

        if (audio->impact > 0) {
            float left = (float)audio->impact--/(AUDIO_RATE/2);
            effects += left*left*(0.33f*noise+0.21f*sinf(2*pi*(50*left+20)*left));
        }
        if (audio->turbulence > 0) {
            float left = (float)audio->turbulence--/(AUDIO_RATE/2);
            audio->turbulence_noise = approach(audio->turbulence_noise,noise,0.12f);
            float rattle = 0.48f+0.52f*fabsf(sinf(2*pi*19*t));
            effects += left*left*rattle*(0.39f*audio->turbulence_noise+0.13f*sinf(2*pi*62*t));
        }
        if (audio->restart > 0) {
            float left = (float)audio->restart--/(AUDIO_RATE/5);
            effects += 0.12f*left*sinf(2*pi*(140-65*left)*left);
        }
        if (audio->missile_launch > 0) {
            float left = (float)audio->missile_launch--/(AUDIO_RATE/7);
            effects += 0.23f*left*left*(noise*0.52f+sinf(pi*(7+14*left)*left)*0.48f);
        }
        if (audio->rescue > 0) {
            float age = 1-(float)audio->rescue--/(AUDIO_RATE/4);
            float note = age < 0.46f ? 3.2f*age : 3.2f*0.46f+4.3f*(age-0.46f);
            effects += 0.11f*sinf(2*pi*note*36)*clamp(age*24,0,1)*(1-age);
        }
        if (audio->missile_hit > 0) {
            float left = (float)audio->missile_hit--/(AUDIO_RATE/4);
            effects += 0.18f*left*left*(noise*0.75f+sinf(2*pi*22*left)*0.25f);
        }
        out[i] = audio->muted ? 0 : clamp(master_gain*(ambient+effects_gain*effects),-1,1);
    }
}

void toggle_audio_mute(Audio *audio)
{
    audio->muted = !audio->muted;
    if (audio->device) SDL_ClearQueuedAudio(audio->device);
}

void queue_audio(Audio *audio, float thrust, const Ship *ship, float dt)
{
    if (!audio->device) return;
    EngineTarget targets[ENEMY_SLOTS] = {0};
    if (!ship->dead && ship->transit <= 0) {
        Vec velocity = dt > 0 ? mul(ship->frame_motion,1/dt) : (Vec){0};
        for (int i = 0; i < ENEMY_SLOTS; i++)
            targets[i] = enemy_engine_target(&ship->enemies[i],ship->pos,velocity);
    }
    float block[AUDIO_BLOCK];
    while (SDL_GetQueuedAudioSize(audio->device) < 3*sizeof block) {
        synthesize(audio,block,thrust,targets);
        if (SDL_QueueAudio(audio->device,block,sizeof block) < 0) break;
    }
}


bool engine_audio_smoke_test(void)
{
    Enemy jet = {.pos = {0,0,45}, .velocity = {0,0,-140}, .remaining = 1};
    Vec listener = {0};
    EngineTarget approaching = enemy_engine_target(&jet,listener,listener);
    jet.velocity.z = -jet.velocity.z;
    EngineTarget receding = enemy_engine_target(&jet,listener,listener);
    jet.pos.z = 350;
    EngineTarget distant = enemy_engine_target(&jet,listener,listener);
    jet.pos.z = 650;
    EngineTarget out_of_range = enemy_engine_target(&jet,listener,listener);
    Audio audio = {0};
    float out[AUDIO_BLOCK];
    EngineTarget targets[ENEMY_SLOTS] = {approaching};
    toggle_audio_mute(&audio);
    synthesize(&audio,out,1,targets);
    for (int i = 0; i < AUDIO_BLOCK; i++)
        if (out[i] != 0) return false;
    toggle_audio_mute(&audio);
    synthesize(&audio,out,1,targets);
    return out[0] != 0 && approaching.frequency > receding.frequency && distant.gain > 0 &&
           approaching.gain > distant.gain && out_of_range.gain == 0;
}
