#include "internal.h"

bool load_radio(Radio *radio)
{
    char *directory = SDL_GetBasePath();
    if (!directory) return false;
    const char filename[] = "radio.wav";
    size_t size = strlen(directory)+sizeof filename;
    char *path = SDL_malloc(size);
    if (!path) {
        SDL_free(directory);
        return false;
    }
    SDL_snprintf(path,size,"%s%s",directory,filename);
    SDL_AudioSpec format;
    Uint32 length = 0;
    bool loaded = SDL_LoadWAV(path,&format,&radio->voice,&length) != NULL;
    SDL_free(path);
    SDL_free(directory);
    if (!loaded) return false;
    if (format.freq != RADIO_RATE || format.format != AUDIO_U8 ||
        format.channels != 1 || length != RADIO_SLOT*RADIO_LINES) {
        SDL_FreeWAV(radio->voice);
        radio->voice = NULL;
        return false;
    }
    for (int i = 0; i < RADIO_LINES; i++) {
        unsigned end = RADIO_SLOT;
        const Uint8 *voice = radio->voice+i*RADIO_SLOT;
        while (end && voice[end-1] == 128) end--;
        radio->lengths[i] = end;
    }
    radio->enabled = false;
    radio->last_spoken = -1;
    radio->random = (uint32_t)SDL_GetPerformanceCounter();
    return true;
}

static uint32_t radio_random(Radio *radio)
{
    radio->random = radio->random*1664525u+1013904223u;
    return radio->random >> 8;
}

float radio_sample(Radio *radio, uint64_t sample, float noise)
{
    if (!radio->enabled || sample < radio->next) return 0;
    unsigned age = (unsigned)(sample-radio->next);
    if (age == 0) {
        uint32_t choice = radio_random(radio);
        radio->clip = (int)(choice%RADIO_LINES);
        if (radio->last_spoken >= 0 && (choice >> 8)%7 == 0) {
            radio->clip = RADIO_LINES;
        } else {
            if (radio->clip == radio->last_spoken) radio->clip = (radio->clip+1)%RADIO_LINES;
            radio->last_spoken = radio->clip;
        }
        radio->gain = 0.19f+0.07f*(radio_random(radio)%256)/255;
        radio->previous_noise = 0;
    }
    bool speaking = radio->clip < RADIO_LINES;
    unsigned voice_length = speaking ? radio->lengths[radio->clip]*RADIO_STEP : 0;
    unsigned close = RADIO_OPEN+voice_length;
    if (age >= close+RADIO_CLOSE) {
        radio->next = sample+AUDIO_RATE*(9+radio_random(radio)%16u);
        return 0;
    }

    float hiss = noise-radio->previous_noise*0.68f;
    radio->previous_noise = noise;
    if (age < RADIO_OPEN || age >= close) {
        bool opening = age < RADIO_OPEN;
        unsigned edge_age = opening ? age : age-close;
        float progress = (float)edge_age/(opening ? RADIO_OPEN : RADIO_CLOSE);
        float burst = (1-progress)*(1-progress);
        float click = progress < 0.09f ?
            0.05f*(1-progress/0.09f)*sinf(2*pi*1020*edge_age/AUDIO_RATE) : 0;
        return hiss*(0.012f+0.086f*burst)+click;
    }

    unsigned elapsed = age-RADIO_OPEN;
    unsigned frame = elapsed/RADIO_STEP;
    const Uint8 *voice = radio->voice+radio->clip*RADIO_SLOT;
    float a = voice[frame]-128;
    float b = frame+1 < radio->lengths[radio->clip] ? voice[frame+1]-128 : 0;
    float speech = approach(a,b,(float)(elapsed%RADIO_STEP)/RADIO_STEP)/128.0f;
    return radio->gain*speech/(1+0.30f*fabsf(speech))+0.012f*hiss;
}

static void synthesize(Audio *audio, float out[AUDIO_BLOCK], float thrust)
{
    const float effects_gain = 0.45f;
    const float master_gain = 0.60f;
    const float radio_gain = 0.60f;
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
        float radio = radio_sample(&audio->radio,audio->samples,noise);
        out[i] = clamp(master_gain*(ambient+effects_gain*effects+radio_gain*radio),-1,1);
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
