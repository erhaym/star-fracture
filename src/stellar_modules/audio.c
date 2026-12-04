#include "internal.h"

static void synthesize(Audio *audio, float out[AUDIO_BLOCK], float thrust)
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
        out[i] = clamp(master_gain*(ambient+effects_gain*effects),-1,1);
    }
}

void queue_audio(Audio *audio, float thrust)
{
    if (!audio->device) return;
    float block[AUDIO_BLOCK];
    while (SDL_GetQueuedAudioSize(audio->device) < 3*sizeof block) {
        synthesize(audio,block,thrust);
        if (SDL_QueueAudio(audio->device,block,sizeof block) < 0) break;
    }
}
