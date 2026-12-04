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
    return (SDL_Rect){(104+index*110)*MENU_SCALE,174*MENU_SCALE,102*MENU_SCALE,46*MENU_SCALE};
}

static const SDL_Rect play_button = {250*MENU_SCALE,241*MENU_SCALE,140*MENU_SCALE,34*MENU_SCALE};
static const SDL_Rect quit_button = {250*MENU_SCALE,285*MENU_SCALE,140*MENU_SCALE,34*MENU_SCALE};

static const SDL_Rect mode_buttons[] = {
    {120*MENU_SCALE,197*MENU_SCALE,192*MENU_SCALE,40*MENU_SCALE},
    {328*MENU_SCALE,197*MENU_SCALE,192*MENU_SCALE,40*MENU_SCALE}
};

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

static void draw_launch_menu(int selected, SDL_Point mouse, float time, int mode_choice)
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

    draw_menu_chase(sky,time);
    draw_menu_title(time);
    if (mode_choice >= 0) {
        const char *names[] = {"EXPLORE","DOGFIGHT (BETA)"};
        for (int i = 0; i < 2; i++) {
            SDL_Rect box = mode_buttons[i];
            menu_button(box,i == mode_choice,SDL_PointInRect(&mouse,&box));
            menu_label(box,box.y+13*MENU_SCALE,2,names[i],0xff9affb1);
        }
        menu_button(quit_button,false,SDL_PointInRect(&mouse,&quit_button));
        menu_label(quit_button,quit_button.y+10*MENU_SCALE,2,"BACK",0xff80ff9e);
        return;
    }
    for (int i = 0; i < QUALITY_COUNT; i++) {
        SDL_Rect box = quality_button(i);
        bool active = i == selected;
        menu_button(box,active,SDL_PointInRect(&mouse,&box));
        menu_label(box,box.y+8*MENU_SCALE,2,qualities[i].name,active ? 0xff8affaa : 0xff68ba77);
        char dimensions[16];
        snprintf(dimensions,sizeof dimensions,"%d X %d",qualities[i].width,qualities[i].height);
        menu_label(box,box.y+32*MENU_SCALE,1,dimensions,active ? 0xff70de89 : 0xff5d9668);
    }
    menu_button(play_button,true,SDL_PointInRect(&mouse,&play_button));
    if (SDL_PointInRect(&mouse,&play_button))
        rect(play_button.x+MENU_SCALE,play_button.y+MENU_SCALE,
             play_button.w-2*MENU_SCALE,play_button.h-2*MENU_SCALE,0xff174323);
    menu_label(play_button,play_button.y+10*MENU_SCALE,2,"PLAY",0xff9affb1);
    menu_button(quit_button,false,SDL_PointInRect(&mouse,&quit_button));
    menu_label(quit_button,quit_button.y+10*MENU_SCALE,2,"QUIT",0xff80ff9e);

}

bool present_frame(SDL_Renderer *renderer, SDL_Texture *texture)
{
    if (SDL_UpdateTexture(texture,NULL,pixels,WIDTH*(int)sizeof *pixels) < 0 ||
        SDL_RenderClear(renderer) < 0 || SDL_RenderCopy(renderer,texture,NULL,NULL) < 0)
        return false;
    SDL_RenderPresent(renderer);
    return true;
}

int launch_menu(SDL_Renderer *renderer, SDL_Texture *texture, int selected, bool *dogfight)
{
    SDL_Point mouse = {-1,-1};
    int mode_choice = -1;
    Uint64 start = SDL_GetPerformanceCounter();
    for (;;) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT) return -1;
            if (event.type == SDL_MOUSEMOTION)
                mouse = (SDL_Point){event.motion.x,event.motion.y};
            if (event.type == SDL_MOUSEBUTTONUP && event.button.button == SDL_BUTTON_LEFT) {
                mouse = (SDL_Point){event.button.x,event.button.y};
                if (mode_choice >= 0) {
                    for (int i = 0; i < 2; i++) {
                        if (!SDL_PointInRect(&mouse,&mode_buttons[i])) continue;
                        *dogfight = i == 1;
                        return selected;
                    }
                    if (SDL_PointInRect(&mouse,&quit_button)) mode_choice = -1;
                } else {
                    for (int i = 0; i < QUALITY_COUNT; i++) {
                        SDL_Rect box = quality_button(i);
                        if (SDL_PointInRect(&mouse,&box)) selected = i;
                    }
                    if (SDL_PointInRect(&mouse,&play_button)) mode_choice = 0;
                    if (SDL_PointInRect(&mouse,&quit_button)) return -1;
                }
            }
            if (event.type != SDL_KEYDOWN) continue;
            SDL_Keycode key = event.key.keysym.sym;
            if (event.key.repeat) continue;
            if (key == SDLK_RETURN || key == SDLK_KP_ENTER) {
                if (mode_choice >= 0) {
                    *dogfight = mode_choice == 1;
                    return selected;
                }
                mode_choice = 0;
            } else if (mode_choice >= 0) {
                if (key == SDLK_ESCAPE) mode_choice = -1;
                if (key == SDLK_LEFT) mode_choice = 0;
                if (key == SDLK_RIGHT) mode_choice = 1;
            } else {
                if (key == SDLK_LEFT) selected = (selected+QUALITY_COUNT-1)%QUALITY_COUNT;
                if (key == SDLK_RIGHT) selected = (selected+1)%QUALITY_COUNT;
            }
        }
        float time = (float)((double)(SDL_GetPerformanceCounter()-start)/SDL_GetPerformanceFrequency());
        draw_launch_menu(selected,mouse,time,mode_choice);
        if (!present_frame(renderer,texture)) return -2;
        SDL_Delay(8);
    }
}

bool quality_smoke_test(void)
{
    set_menu_resolution();
    SDL_Point mouse = {-1,-1};
    draw_launch_menu(DEFAULT_QUALITY,mouse,0,-1);
    SDL_Rect default_button = quality_button(DEFAULT_QUALITY);
    if (pixels[default_button.y*WIDTH+default_button.x] != 0xff66e888) return false;
    draw_launch_menu(DEFAULT_QUALITY,mouse,0,1);
    SDL_Rect dogfight_button = mode_buttons[1];
    if (pixels[dogfight_button.y*WIDTH+dogfight_button.x] != 0xff66e888) return false;
    int back_k_x = quit_button.x+(quit_button.w-23*2*MENU_SCALE)/2+18*2*MENU_SCALE;
    int back_y = quit_button.y+10*MENU_SCALE;
    if (pixels[back_y*WIDTH+back_k_x] != 0xff80ff9e) return false;
    for (int mode = 0; mode < 2; mode++) {
        SDL_Event pending;
        while (SDL_PollEvent(&pending)) {}
        const SDL_Keycode choices[] = {SDLK_RETURN,mode ? SDLK_RIGHT : SDLK_LEFT,SDLK_RETURN};
        for (size_t i = 0; i < sizeof choices/sizeof choices[0]; i++) {
            SDL_Event event = {.key = {.type = SDL_KEYDOWN, .keysym.sym = choices[i]}};
            if (SDL_PushEvent(&event) != 1) return false;
        }
        bool dogfight = mode == 0;
        if (launch_menu(NULL,NULL,DEFAULT_QUALITY,&dogfight) != DEFAULT_QUALITY ||
            dogfight != (mode == 1)) return false;
    }
    for (int pass = 0; pass < 2; pass++) {
        draw_launch_menu(DEFAULT_QUALITY,mouse,pass*3+0.95f,-1);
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
