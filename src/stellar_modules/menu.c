#include "internal.h"

const Quality qualities[] = {
    {"POTATO",480,270}, {"LOW",640,360}, {"HIGH",960,540}, {"ULTRA",1280,720}
};

void set_quality(int quality)
{
    WIDTH = qualities[quality].width;
    HEIGHT = qualities[quality].height;
    focal = HEIGHT*(269.3333f/360);
}

void set_menu_resolution(void)
{
    WIDTH = MENU_WIDTH;
    HEIGHT = MENU_HEIGHT;
    focal = HEIGHT*(269.3333f/360);
}

static SDL_Rect quality_button(int index)
{
    return (SDL_Rect){(104+index*110)*MENU_SCALE,196*MENU_SCALE,102*MENU_SCALE,46*MENU_SCALE};
}

static const SDL_Rect play_button = {202*MENU_SCALE,156*MENU_SCALE,236*MENU_SCALE,48*MENU_SCALE};
static const SDL_Rect quit_button = {250*MENU_SCALE,286*MENU_SCALE,140*MENU_SCALE,30*MENU_SCALE};
static const SDL_Rect mode_back = {250*MENU_SCALE,285*MENU_SCALE,140*MENU_SCALE,34*MENU_SCALE};

static const SDL_Rect mode_buttons[] = {
    {120*MENU_SCALE,197*MENU_SCALE,192*MENU_SCALE,40*MENU_SCALE},
    {328*MENU_SCALE,197*MENU_SCALE,192*MENU_SCALE,40*MENU_SCALE}
};

static const SDL_Rect resolution_button = {143*MENU_SCALE,233*MENU_SCALE,170*MENU_SCALE,34*MENU_SCALE};
static const SDL_Rect customize_button = {327*MENU_SCALE,233*MENU_SCALE,170*MENU_SCALE,34*MENU_SCALE};
enum { WELCOME_PLAY, WELCOME_RESOLUTION, WELCOME_SKIN };
static const SDL_Rect customize_save = {378*MENU_SCALE,306*MENU_SCALE,103*MENU_SCALE,34*MENU_SCALE};
static const SDL_Rect customize_back = {496*MENU_SCALE,306*MENU_SCALE,103*MENU_SCALE,34*MENU_SCALE};

static SDL_Rect preset_button(int preset)
{
    return (SDL_Rect){378*MENU_SCALE,(94+preset*43)*MENU_SCALE,221*MENU_SCALE,30*MENU_SCALE};
}

static void menu_label(SDL_Rect box, int y, int size, const char *text, uint32_t color)
{
    size *= MENU_SCALE;
    int width = ((int)strlen(text)*6-1)*size;
    hud_text(box.x+(box.w-width)/2,y,size,text,color);
}

static void menu_button(SDL_Rect box, bool active, bool hovered)
{
    uint32_t fill = active ? 0x102817 : hovered ? 0x0b1c10 : 0x060d08;
    uint32_t border = active ? 0xff66e888 : hovered ? 0xff3e9857 : 0xff204c2c;
    hud_shade(box.x,box.y,box.w,box.h,fill,0.94f);
    rect(box.x,box.y,box.w,MENU_SCALE,border);
    rect(box.x,box.y+box.h-MENU_SCALE,box.w,MENU_SCALE,border);
    rect(box.x,box.y,MENU_SCALE,box.h,border);
    rect(box.x+box.w-MENU_SCALE,box.y,MENU_SCALE,box.h,border);
}

static void draw_play_button(SDL_Point mouse, float time)
{
    bool hovered = SDL_PointInRect(&mouse,&play_button);
    float pulse = 0.62f+0.38f*(0.5f+0.5f*sinf(time*2.7f));
    float glow = hovered ? 1 : pulse;
    SDL_Rect box = play_button;
    const int spread = 18*MENU_SCALE;
    for (int y = box.y-spread; y < box.y+box.h+spread; y++) {
        float dy = fmaxf(0,fmaxf(box.y-y,y-(box.y+box.h-1)));
        for (int x = box.x-spread; x < box.x+box.w+spread; x++) {
            float dx = fmaxf(0,fmaxf(box.x-x,x-(box.x+box.w-1)));
            if (dx == 0 && dy == 0) continue;
            float radius_squared = (dx*dx+dy*dy)/(spread*spread);
            float falloff = fmaxf(0,1-radius_squared);
            float alpha = 0.19f*glow*falloff*falloff*falloff;
            int index = y*WIDTH+x;
            pixels[index] = mix_color(pixels[index],0x64df88,alpha);
        }
    }
    menu_button(box,true,hovered);
    for (int y = MENU_SCALE; y < box.h-MENU_SCALE; y++) {
        float shine = 1-(float)y/box.h;
        hud_shade(box.x+MENU_SCALE,box.y+y,box.w-2*MENU_SCALE,1,0x65ef8c,
                  (hovered ? 0.30f : 0.22f*pulse)*shine*shine);
    }
    rect(box.x,box.y,box.w,MENU_SCALE,0xff78d996);
    menu_label(box,box.y+(box.h-21*MENU_SCALE)/2,3,"PLAY",0xffd0ffdb);
}

static void draw_menu_chase(Camera cam, float time)
{
    float pass = floorf(time/3);
    float phase = time-pass*3;
    float direction = fmodf(pass,2) < 1 ? 1 : -1;
    Vec forward = unit((Vec){direction,-0.035f,0.25f});
    Vec right = unit(cross((Vec){0,1,0},forward));
    for (int i = 0; i < 5; i++) {
        float x = (-75+phase*355-i*43)*MENU_SCALE;
        if (direction < 0) x = WIDTH-x;
        if (x < -55*MENU_SCALE || x > WIDTH+55*MENU_SCALE) continue;
        float y = (129+7*sinf(phase*2-i*0.52f)+(i%2 ? 9 : -4))*MENU_SCALE;
        float z = 81+i*9;
        Camera pose = {{(x-WIDTH*0.5f)*z/focal,(HEIGHT*0.5f-y)*z/focal,z},
                       right,cross(forward,right),forward};
        if (i == 0) draw_spacefighter(cam,pose,-direction*0.23f,0.93f,time);
        else draw_enemy_fighter(cam,pose);
    }
}

static bool title_pixel(const char *title, int glyph_width, float x, float y)
{
    if (x < 0 || x >= glyph_width || y < 0 || y >= 7) return false;
    int col = (int)x, row = (int)y;
    return (hud_glyphs[(unsigned char)title[col/6]][row] & (16u >> (col%6))) != 0;
}

static void draw_menu_title(float time)
{
    static const char title[] = "STAR FRACTURE";
    enum { TITLE_GLYPH_WIDTH = (sizeof title-1)*6-1 };
    float phase = fmodf(time,3);
    float bounce = phase < 0.62f ? sinf(phase*pi/0.62f)*(1-phase/0.62f) : 0;
    float scale = (5.0f+0.78f*bounce)*MENU_SCALE;
    float tilt = -0.051f-0.020f*bounce;
    float cs = cosf(tilt), sn = sinf(tilt);
    float cx = WIDTH*0.5f, cy = (81-6*bounce)*MENU_SCALE;
    float span_x = scale*(TITLE_GLYPH_WIDTH*0.5f+2);
    float span_y = scale*(3.5f+TITLE_GLYPH_WIDTH*0.5f*fabsf(sn)+1);
    for (int y = (int)(cy-span_y); y <= (int)(cy+span_y); y++) {
        for (int x = (int)(cx-span_x); x <= (int)(cx+span_x); x++) {
            int coverage = 0;
            for (int sy = 0; sy < 2; sy++) {
                for (int sx = 0; sx < 2; sx++) {
                    float dx = x+0.25f+sx*0.5f-cx, dy = y+0.25f+sy*0.5f-cy;
                    coverage += title_pixel(title,TITLE_GLYPH_WIDTH,
                        TITLE_GLYPH_WIDTH*0.5f+(dx*cs+dy*sn)/scale,
                        3.5f+(-dx*sn+dy*cs)/scale);
                }
            }
            if (coverage) {
                int i = y*WIDTH+x;
                pixels[i] = mix_color(pixels[i],0x80ff9e,coverage*0.25f);
            }
        }
    }
}

static void draw_customize(SDL_Point mouse, float time, JetPreset draft, bool save_failed)
{
    static const char *names[JET_PRESET_COUNT] = {
        "MARBLE","LIGHT CAMO","DARK CAMO","STEALTH DELTA"
    };
    SDL_Rect preview = {41*MENU_SCALE,69*MENU_SCALE,313*MENU_SCALE,210*MENU_SCALE};
    center_text(23*MENU_SCALE,3*MENU_SCALE,"SPACEJET SKIN",0xff80ff9e);
    menu_button(preview,false,false);

    Camera camera = {{0,0,0},{1,0,0},{0,1,0},{0,0,1}};
    float yaw = 0.95f*time;
    Vec up = {0,0.83f,-0.56f};
    Vec forward = unit((Vec){sinf(yaw),0.56f*cosf(yaw),0.83f*cosf(yaw)});
    Vec right = unit(cross(up,forward));
    float z = 19;
    float center_x = preview.x+preview.w*0.5f;
    float center_y = preview.y+preview.h*0.5f;
    Camera pose = {{(center_x-WIDTH*0.5f)*z/focal,(HEIGHT*0.5f-center_y)*z/focal,z},
                   right,cross(forward,right),forward};
    Ship model = {.jet_preset = draft};
    draw_player_jet(camera,pose,0.15f,time,&model);

    for (int i = 0; i < JET_PRESET_COUNT; i++) {
        SDL_Rect box = preset_button(i);
        menu_button(box,i == (int)draft,SDL_PointInRect(&mouse,&box));
        hud_text(box.x+11*MENU_SCALE,box.y+8*MENU_SCALE,2*MENU_SCALE,names[i],
                 i == (int)draft ? 0xff9affb1 : 0xff79be89);
    }
    menu_button(customize_save,true,SDL_PointInRect(&mouse,&customize_save));
    menu_label(customize_save,customize_save.y+10*MENU_SCALE,2,"SAVE",0xff9affb1);
    menu_button(customize_back,false,SDL_PointInRect(&mouse,&customize_back));
    menu_label(customize_back,customize_back.y+10*MENU_SCALE,2,"BACK",0xff80ff9e);
    if (save_failed) hud_text(42*MENU_SCALE,318*MENU_SCALE,2*MENU_SCALE,"SAVE FAILED",0xffff977d);
}

static void draw_launch_menu(int selected, SDL_Point mouse, float time, int mode_choice,
                             int draft, bool save_failed, bool resolution_open, int welcome_focus)
{
    Camera sky = {{0,0,0},{1,0,0},{0,1,0},{0,0,1}};
    for (int i = 0; i < WIDTH*HEIGHT; i++) pixels[i] = 0xff000000;
    memset(depth,0,(size_t)WIDTH*HEIGHT*sizeof *depth);
    draw_stars(sky,time);
    for (int comet = 0; comet < 3; comet++) {
        float speed = 61+comet*13;
        float path = fmodf(time*speed+comet*111,WIDTH/MENU_SCALE+200);
        float head = path-95;
        float altitude = 17+comet*101+path*(comet%2 == 0 ? 0.13f : -0.07f);
        for (int tail = 56*MENU_SCALE; tail >= 0; tail--) {
            int x = (int)(head*MENU_SCALE)-tail;
            int y = (int)(altitude*MENU_SCALE-tail*(comet%2 == 0 ? 0.13f : -0.07f));
            if (x < 0 || x >= WIDTH || y < 0 || y >= HEIGHT) continue;
            float light = 1-tail/(57.0f*MENU_SCALE);
            int index = y*WIDTH+x;
            pixels[index] = mix_color(pixels[index],0xa6d7f8,light*light*0.87f);
        }
    }

    if (draft >= 0) {
        draw_customize(mouse,time,(JetPreset)draft,save_failed);
        return;
    }
    draw_menu_chase(sky,time);
    draw_menu_title(time);
    if (mode_choice >= 0) {
        const char *names[] = {"EXPLORE","DOGFIGHT (BETA)"};
        for (int i = 0; i < 2; i++) {
            SDL_Rect box = mode_buttons[i];
            menu_button(box,i == mode_choice,SDL_PointInRect(&mouse,&box));
            menu_label(box,box.y+13*MENU_SCALE,2,names[i],0xff9affb1);
        }
        menu_button(mode_back,false,SDL_PointInRect(&mouse,&mode_back));
        menu_label(mode_back,mode_back.y+10*MENU_SCALE,2,"BACK",0xff80ff9e);
        return;
    }
    if (resolution_open) {
        center_text(153*MENU_SCALE,2*MENU_SCALE,"RESOLUTION",0xff9affb1);
        for (int i = 0; i < QUALITY_COUNT; i++) {
            SDL_Rect box = quality_button(i);
            bool active = i == selected;
            menu_button(box,active,SDL_PointInRect(&mouse,&box));
            menu_label(box,box.y+8*MENU_SCALE,2,qualities[i].name,active ? 0xff8affaa : 0xff68ba77);
            char dimensions[16];
            snprintf(dimensions,sizeof dimensions,"%d X %d",qualities[i].width,qualities[i].height);
            menu_label(box,box.y+32*MENU_SCALE,1,dimensions,active ? 0xff70de89 : 0xff5d9668);
        }
        menu_button(mode_back,false,SDL_PointInRect(&mouse,&mode_back));
        menu_label(mode_back,mode_back.y+10*MENU_SCALE,2,"BACK",0xff80ff9e);
        return;
    }
    draw_play_button(mouse,time);
    menu_button(resolution_button,welcome_focus == WELCOME_RESOLUTION,
                SDL_PointInRect(&mouse,&resolution_button));
    menu_label(resolution_button,resolution_button.y+10*MENU_SCALE,2,"RESOLUTION",0xff9affb1);
    menu_button(customize_button,welcome_focus == WELCOME_SKIN,
                SDL_PointInRect(&mouse,&customize_button));
    menu_label(customize_button,customize_button.y+10*MENU_SCALE,2,"SPACEJET SKIN",0xff9affb1);
    menu_button(quit_button,false,SDL_PointInRect(&mouse,&quit_button));
    menu_label(quit_button,quit_button.y+8*MENU_SCALE,2,"QUIT",0xff80ff9e);
}

bool present_frame(SDL_Renderer *renderer, SDL_Texture *texture)
{
    if (SDL_UpdateTexture(texture,NULL,pixels,WIDTH*(int)sizeof *pixels) < 0 ||
        SDL_RenderClear(renderer) < 0 || SDL_RenderCopy(renderer,texture,NULL,NULL) < 0)
        return false;
    SDL_RenderPresent(renderer);
    return true;
}

int launch_menu(SDL_Renderer *renderer, SDL_Texture *texture, int selected, bool *dogfight,
                Audio *audio, JetPreset *preset, const char *path)
{
    SDL_Point mouse = {-1,-1};
    int mode_choice = -1, draft = -1;
    bool save_failed = false, resolution_open = false;
    int welcome_focus = WELCOME_PLAY;
    Uint64 start = SDL_GetPerformanceCounter();
    for (;;) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT) return -1;
            if (event.type == SDL_MOUSEMOTION)
                mouse = (SDL_Point){event.motion.x,event.motion.y};
            bool click = event.type == SDL_MOUSEBUTTONUP && event.button.button == SDL_BUTTON_LEFT;
            if (click) mouse = (SDL_Point){event.button.x,event.button.y};
            SDL_Keycode key = event.type == SDL_KEYDOWN && !event.key.repeat
                ? event.key.keysym.sym : SDLK_UNKNOWN;
            if (key == SDLK_m) toggle_audio_mute(audio);
            if (draft >= 0) {
                if (click) {
                    for (int i = 0; i < JET_PRESET_COUNT; i++) {
                        SDL_Rect box = preset_button(i);
                        if (SDL_PointInRect(&mouse,&box)) draft = i;
                    }
                }
                if (key == SDLK_UP) draft = (draft+JET_PRESET_COUNT-1)%JET_PRESET_COUNT;
                if (key == SDLK_DOWN) draft = (draft+1)%JET_PRESET_COUNT;
                if (key == SDLK_ESCAPE || (click && SDL_PointInRect(&mouse,&customize_back))) {
                    draft = -1;
                    save_failed = false;
                } else if (key == SDLK_RETURN || key == SDLK_KP_ENTER ||
                           (click && SDL_PointInRect(&mouse,&customize_save))) {
                    save_failed = !save_jet_preset(path,(JetPreset)draft);
                    if (!save_failed) {
                        *preset = (JetPreset)draft;
                        draft = -1;
                        welcome_focus = WELCOME_PLAY;
                    }
                }
                continue;
            }
            if (resolution_open) {
                if (click) {
                    for (int i = 0; i < QUALITY_COUNT; i++) {
                        SDL_Rect box = quality_button(i);
                        if (SDL_PointInRect(&mouse,&box)) selected = i;
                    }
                }
                if (key == SDLK_LEFT) selected = (selected+QUALITY_COUNT-1)%QUALITY_COUNT;
                if (key == SDLK_RIGHT) selected = (selected+1)%QUALITY_COUNT;
                if (key == SDLK_ESCAPE || key == SDLK_RETURN || key == SDLK_KP_ENTER ||
                    (click && SDL_PointInRect(&mouse,&mode_back))) {
                    resolution_open = false;
                    welcome_focus = WELCOME_PLAY;
                }
                continue;
            }
            if (click) {
                if (mode_choice >= 0) {
                    for (int i = 0; i < 2; i++) {
                        if (!SDL_PointInRect(&mouse,&mode_buttons[i])) continue;
                        *dogfight = i == 1;
                        return selected;
                    }
                    if (SDL_PointInRect(&mouse,&mode_back)) mode_choice = -1;
                } else {
                    if (SDL_PointInRect(&mouse,&play_button)) {
                        mode_choice = 0;
                        welcome_focus = WELCOME_PLAY;
                    }
                    if (SDL_PointInRect(&mouse,&resolution_button)) resolution_open = true;
                    if (SDL_PointInRect(&mouse,&customize_button)) draft = *preset;
                    if (SDL_PointInRect(&mouse,&quit_button)) return -1;
                }
            }
            if (key == SDLK_UNKNOWN) continue;
            if (key == SDLK_RETURN || key == SDLK_KP_ENTER) {
                if (mode_choice >= 0) {
                    *dogfight = mode_choice == 1;
                    return selected;
                }
                if (welcome_focus == WELCOME_SKIN) draft = *preset;
                else if (welcome_focus == WELCOME_RESOLUTION) resolution_open = true;
                else mode_choice = 0;
            } else if (mode_choice >= 0) {
                if (key == SDLK_ESCAPE) mode_choice = -1;
                if (key == SDLK_LEFT) mode_choice = 0;
                if (key == SDLK_RIGHT) mode_choice = 1;
            } else {
                if (key == SDLK_DOWN || key == SDLK_LEFT) welcome_focus = WELCOME_RESOLUTION;
                if (key == SDLK_RIGHT) welcome_focus = WELCOME_SKIN;
                if (key == SDLK_UP) welcome_focus = WELCOME_PLAY;
            }
        }
        float time = (float)((double)(SDL_GetPerformanceCounter()-start)/SDL_GetPerformanceFrequency());
        draw_launch_menu(selected,mouse,time,mode_choice,draft,save_failed,resolution_open,welcome_focus);
        if (!present_frame(renderer,texture)) return -2;
        SDL_Delay(8);
    }
}

bool quality_smoke_test(void)
{
    set_menu_resolution();
    SDL_Point mouse = {-1,-1};
    draw_launch_menu(DEFAULT_QUALITY,mouse,0,-1,-1,false,true,WELCOME_PLAY);
    SDL_Rect default_button = quality_button(DEFAULT_QUALITY);
    if (pixels[default_button.y*WIDTH+default_button.x] != 0xff66e888) return false;
    draw_launch_menu(DEFAULT_QUALITY,mouse,0,1,-1,false,false,WELCOME_PLAY);
    SDL_Rect dogfight_button = mode_buttons[1];
    if (pixels[dogfight_button.y*WIDTH+dogfight_button.x] != 0xff66e888) return false;
    int back_k_x = mode_back.x+(mode_back.w-23*2*MENU_SCALE)/2+18*2*MENU_SCALE;
    int back_y = mode_back.y+10*MENU_SCALE;
    if (pixels[back_y*WIDTH+back_k_x] != 0xff80ff9e) return false;
    for (int mode = 0; mode < 2; mode++) {
        SDL_Event pending;
        while (SDL_PollEvent(&pending)) {}
        const SDL_Keycode choices[] = {SDLK_m,SDLK_RETURN,mode ? SDLK_RIGHT : SDLK_LEFT,SDLK_RETURN};
        for (size_t i = 0; i < sizeof choices/sizeof choices[0]; i++) {
            SDL_Event event = {.key = {.type = SDL_KEYDOWN, .keysym.sym = choices[i]}};
            if (SDL_PushEvent(&event) != 1) return false;
        }
        bool dogfight = mode == 0;
        Audio audio = {0};
        JetPreset preset = JET_MARBLE;
        if (launch_menu(NULL,NULL,DEFAULT_QUALITY,&dogfight,&audio,&preset,NULL) != DEFAULT_QUALITY ||
            dogfight != (mode == 1) || !audio.muted) return false;
    }
    for (int i = 0; i < JET_PRESET_COUNT; i++) {
        draw_launch_menu(DEFAULT_QUALITY,mouse,0.7f,-1,i,false,false,WELCOME_PLAY);
        int model_pixels = 0;
        for (int y = 69*MENU_SCALE; y < 279*MENU_SCALE; y++)
            for (int x = 41*MENU_SCALE; x < 354*MENU_SCALE; x++)
                model_pixels += depth[y*WIDTH+x] > 0;
        if (model_pixels < 500) return false;
    }
    SDL_Event pending;
    while (SDL_PollEvent(&pending)) {}
    const SDL_Rect buttons[] = {resolution_button,quality_button(1),mode_back,
                                customize_button,preset_button(JET_STEALTH_DELTA),
                                customize_save,play_button,mode_buttons[0]};
    for (size_t i = 0; i < sizeof buttons/sizeof buttons[0]; i++) {
        SDL_Event click = {.button = {.type = SDL_MOUSEBUTTONUP, .button = SDL_BUTTON_LEFT,
                          .x = buttons[i].x+1, .y = buttons[i].y+1}};
        if (SDL_PushEvent(&click) != 1) return false;
    }
    Audio audio = {0};
    JetPreset preset = JET_MARBLE;
    bool dogfight = true;
    if (launch_menu(NULL,NULL,DEFAULT_QUALITY,&dogfight,&audio,&preset,NULL) != 1 ||
        preset != JET_STEALTH_DELTA || dogfight) return false;
    for (int pass = 0; pass < 2; pass++) {
        draw_launch_menu(DEFAULT_QUALITY,mouse,pass*3+0.95f,-1,-1,false,false,WELCOME_PLAY);
        int flyby_pixels = 0;
        for (int i = 0; i < WIDTH*HEIGHT; i++) flyby_pixels += depth[i] > 0.008f;
        if (flyby_pixels < 25) return false;
    }
    Camera camera = {{0,0,0},{1,0,0},{0,1,0},{0,0,1}};
    for (int i = 0; i < QUALITY_COUNT; i++) {
        set_quality(i);
        if (WIDTH*HEIGHT > MAX_PIXELS || WIDTH*9 != HEIGHT*16) return false;
        // Potato ends with a partial sky block, which must stay within the frame.
        if (WIDTH*HEIGHT < MAX_PIXELS) pixels[WIDTH*HEIGHT] = 0x12345678;
        draw_red_sky(camera);
        if (WIDTH*HEIGHT < MAX_PIXELS && pixels[WIDTH*HEIGHT] != 0x12345678) return false;
    }
    set_quality(DEFAULT_QUALITY);
    return true;
}

SDL_Texture *create_frame_texture(SDL_Renderer *renderer)
{
    if (SDL_RenderSetLogicalSize(renderer,WIDTH,HEIGHT) < 0) return NULL;
    return SDL_CreateTexture(renderer,SDL_PIXELFORMAT_ARGB8888,
                             SDL_TEXTUREACCESS_STREAMING,WIDTH,HEIGHT);
}
