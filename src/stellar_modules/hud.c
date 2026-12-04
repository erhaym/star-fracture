#include "internal.h"

static bool visor_active;
static int visor_lift[MENU_WIDTH], visor_inset[MENU_HEIGHT];

static int visor_pixel(int x, int y)
{
    // Bend the HUD in two discrete shears so small bitmap glyphs keep every pixel.
    y -= visor_lift[x];
    int inset = visor_inset[y];
    x += x < WIDTH/2 ? inset : -inset;
    return y*WIDTH+x;
}

static void prepare_visor(void)
{
    static int visor_width, visor_height;
    if (WIDTH == visor_width && HEIGHT == visor_height) return;
    visor_width = WIDTH;
    visor_height = HEIGHT;
    for (int x = 0; x < WIDTH; x++) {
        float edge = 2.0f*x/WIDTH-1;
        visor_lift[x] = (int)lroundf(HEIGHT*0.032f*edge*edge);
    }
    for (int y = 0; y < HEIGHT; y++) {
        float edge = 2.0f*y/HEIGHT-1;
        visor_inset[y] = (int)lroundf(HEIGHT*0.018f*edge*edge);
    }
}

void rect(int x, int y, int w, int h, uint32_t color)
{
    for (int j = y; j < y+h; j++)
        for (int i = x; i < x+w; i++)
            pixels[visor_active ? visor_pixel(i,j) : j*WIDTH+i] = color;
}

const unsigned char hud_glyphs[128][7] = {
    ['(']={2,4,8,8,8,4,2}, [')']={8,4,2,2,2,4,8},
    ['A']={14,17,17,31,17,17,17}, ['B']={30,17,17,30,17,17,30},
    ['C']={15,16,16,16,16,16,15}, ['F']={31,16,16,30,16,16,16},
    ['Q']={14,17,17,17,21,18,13}, ['X']={17,17,10,4,10,17,17},
    ['D']={30,17,17,17,17,17,30}, ['E']={31,16,16,30,16,16,31},
    ['G']={14,17,16,23,17,17,15}, ['H']={17,17,17,31,17,17,17},
    ['I']={14,4,4,4,4,4,14}, ['K']={17,18,20,24,20,18,17},
    ['L']={16,16,16,16,16,16,31}, ['M']={17,27,21,21,17,17,17},
    ['N']={17,25,25,21,19,19,17}, ['O']={14,17,17,17,17,17,14},
    ['P']={30,17,17,30,16,16,16}, ['R']={30,17,17,30,20,18,17},
    ['S']={15,16,16,14,1,1,30}, ['T']={31,4,4,4,4,4,4},
    ['U']={17,17,17,17,17,17,14}, ['W']={17,17,17,21,21,27,17},
    ['Y']={17,17,10,4,4,4,4}, ['J']={7,2,2,2,18,18,12},
    ['V']={17,17,17,17,17,10,4}, ['Z']={31,1,2,4,8,16,31},
    ['0']={14,17,19,21,25,17,14}, ['1']={4,12,4,4,4,4,14},
    ['2']={14,17,1,2,4,8,31}, ['3']={30,1,1,14,1,1,30},
    ['4']={2,6,10,18,31,2,2}, ['5']={31,16,16,30,1,1,30},
    ['6']={14,16,16,30,17,17,14}, ['7']={31,1,2,4,8,8,8},
    ['8']={14,17,17,14,17,17,14}, ['9']={14,17,17,15,1,1,14},
    ['+']={0,4,4,31,4,4,0}, ['-']={0,0,0,31,0,0,0},
    ['/']={1,1,2,4,8,16,16}
};

void hud_text(int x, int y, int scale, const char *message, uint32_t color)
{
    for (; *message; message++, x+=6*scale) {
        const unsigned char *glyph = hud_glyphs[(unsigned char)*message&127];
        for (int row = 0; row < 7; row++)
            for (int col = 0; col < 5; col++)
                if (glyph[row] & (16u >> col))
                    rect(x+col*scale,y+row*scale,scale,scale,color);
    }
}

void center_text(int y, int scale, const char *message, uint32_t color)
{
    hud_text((WIDTH-((int)strlen(message)*6-1)*scale)/2,y,scale,message,color);
}

static void instrument_text(int x, int y, int scale, const char *message, uint32_t color)
{
    static const unsigned char glyphs[128][5] = {
        ['B']={14,9,14,9,14}, ['C']={7,8,8,8,7}, ['D']={14,9,9,9,14},
        ['E']={15,8,14,8,15}, ['G']={7,8,11,9,7}, ['H']={9,9,15,9,9},
        ['I']={7,2,2,2,7}, ['K']={9,10,12,10,9}, ['L']={8,8,8,8,15}, ['M']={9,15,15,9,9},
        ['N']={9,13,11,9,9},
        ['O']={6,9,9,9,6}, ['P']={14,9,14,8,8}, ['R']={14,9,14,10,9},
        ['S']={7,8,6,1,14}, ['T']={15,6,6,6,6}, ['U']={9,9,9,9,6},
        ['W']={9,9,9,15,6},
        ['0']={6,11,9,13,6}, ['1']={2,6,2,2,2}, ['2']={14,1,6,8,15},
        ['3']={14,1,6,1,14}, ['4']={9,9,15,1,1}, ['5']={15,8,14,1,14},
        ['6']={7,8,14,9,6}, ['7']={15,1,2,4,4}, ['8']={6,9,6,9,6},
        ['9']={6,9,7,1,14}, ['+']={0,2,7,2,0}, ['-']={0,0,7,0,0},
        ['/']={1,1,2,4,8},
    };
    for (; *message; message++, x+=5*scale) {
        const unsigned char *glyph = glyphs[(unsigned char)*message&127];
        for (int row = 0; row < 5; row++)
            for (int col = 0; col < 4; col++)
                if (glyph[row] & (8u >> col))
                    rect(x+col*scale,y+row*scale,scale,scale,color);
    }
}

void hud_shade(int x, int y, int w, int h, uint32_t color, float alpha)
{
    for (int j = y; j < y+h; j++)
        for (int i = x; i < x+w; i++) {
            int index = visor_active ? visor_pixel(i,j) : j*WIDTH+i;
            pixels[index] = mix_color(pixels[index],color,alpha);
        }
}

static void hud_frame(int x, int y, int w, int h)
{
    const uint32_t accent = 0xff416e78;
    hud_shade(x,y,w,h,0x07141e,0.48f);
    rect(x,y,1,6,accent);
    rect(x,y,9,1,accent);
    rect(x+w-1,y+h-6,1,6,accent);
    rect(x+w-9,y+h-1,9,1,accent);
}

int heading_degrees(float yaw)
{
    int heading = (int)lroundf(yaw*(180/pi))%360;
    return heading < 0 ? heading+360 : heading;
}

void draw_artificial_horizon(int cx, int cy, const Ship *ship)
{
    const int radius = 24;
    const uint32_t sky = 0xff24475e, ground = 0xff614b3c;
    const uint32_t aircraft = 0xfff0cc92;
    Camera pose = orientation(ship);
    float roll_x = pose.right.y, roll_y = pose.up.y;
    float horizon_length = fmaxf(hypotf(roll_x,roll_y),0.001f);
    for (int y = -radius; y <= radius; y++) {
        for (int x = -radius; x <= radius; x++) {
            int distance = x*x+y*y;
            if (distance > radius*radius) continue;
            float u = (float)x/radius, v = -(float)y/radius;
            float ray_z = 0.88f;
            float altitude = (u*roll_x+v*roll_y+pose.forward.y*ray_z)/
                             sqrtf(u*u+v*v+ray_z*ray_z);
            uint32_t color = altitude >= 0 ? sky : ground;
            float line = 1-smoothstep(fabsf(altitude)*34);
            float across = fabsf(u*roll_y-v*roll_x)/horizon_length;
            if (across < 0.40f) {
                for (int mark = 1; mark <= 3; mark++) {
                    if (across > (mark%2 ? 0.25f : 0.39f)) continue;
                    float angle = sinf(mark*pi/18);
                    float strength = 1-smoothstep(fabsf(fabsf(altitude)-angle)*41);
                    line = fmaxf(line,strength*0.65f);
                }
            }
            color = mix_color(color,0xd3e0df,line);
            if (distance >= (radius-1)*(radius-1)) color = 0xff638592;
            pixels[visor_active ? visor_pixel(cx+x,cy+y) : (cy+y)*WIDTH+cx+x] = color;
        }
    }
    rect(cx-14,cy,9,1,aircraft);
    rect(cx+6,cy,9,1,aircraft);
    rect(cx-6,cy,1,3,aircraft);
    rect(cx+6,cy,1,3,aircraft);
    rect(cx-1,cy,3,1,aircraft);
    rect(cx-2,cy-radius-4,5,1,aircraft);
    rect(cx-1,cy-radius-3,3,1,aircraft);
}

int speed_graph_y(float speed)
{
    return 13-(int)lroundf(clamp(speed/310,0,1)*12)+
           (int)lroundf(clamp(-speed/37,0,1)*2);
}

static void draw_speed_history(int x, int y, const Ship *ship)
{
    hud_shade(x,y,SPEED_SAMPLES,16,0x081b25,0.44f);
    for (int i = 0; i < SPEED_SAMPLES; i += 4) rect(x+i,y+13,1,1,0xff3f636b);
    int previous = speed_graph_y(ship->speed_history[ship->next_sample]);
    for (int i = 0; i < SPEED_SAMPLES; i++) {
        unsigned index = (ship->next_sample+i)%SPEED_SAMPLES;
        int current = speed_graph_y(ship->speed_history[index]);
        int top = current < previous ? current : previous;
        rect(x+i,y+top,1,abs(previous-current)+1,0xff5eb5bf);
        previous = current;
    }
    rect(x+SPEED_SAMPLES-1,y+previous,1,1,0xffb7e5df);
}

void draw_flight_hud(const Ship *ship, float flame)
{
    const uint32_t dim = 0xff789ca5, readout = 0xffc1e6e9, warm = 0xffffcc83;
    const int panel_x = 11, panel_y = HEIGHT-72;
    int panel_top = ship->dogfight ? 10 : 19;
    hud_frame(panel_x,panel_y-panel_top,124,61+panel_top);
    char score[16];
    snprintf(score,sizeof score,"%03u",ship->shutdowns);
    instrument_text(panel_x+6,panel_y-5,1,"KILLS",dim);
    instrument_text(panel_x+61,panel_y-5,1,score,readout);
    if (!ship->dogfight) {
        snprintf(score,sizeof score,"%03u",ship->rescued);
        instrument_text(panel_x+6,panel_y-14,1,"RESCUED",dim);
        instrument_text(panel_x+61,panel_y-14,1,score,readout);
    }
    if (fmaxf(fabsf(ship->yaw_thrust),fabsf(ship->pitch_thrust)) > 0.03f)
        instrument_text(panel_x+99,panel_y-5,1,"RCS",0xff80dce5);
    instrument_text(panel_x+6,panel_y+9,1,"SPD",dim);
    char speed[8], attitude[32], heading[12];
    snprintf(speed,sizeof speed,"%+04d",(int)lroundf(ship->speed));
    instrument_text(panel_x+24,panel_y+6,2,speed,readout);
    instrument_text(panel_x+65,panel_y+10,1,"U/S",dim);
    draw_speed_history(panel_x+85,panel_y+5,ship);
    Camera pose = orientation(ship);
    snprintf(attitude,sizeof attitude,"PITCH %+03d  ROLL %+03d",
             (int)lroundf(asinf(clamp(pose.forward.y,-1,1))*(180/pi)),
             (int)lroundf(-atan2f(pose.right.y,pose.up.y)*(180/pi)));
    instrument_text(panel_x+6,panel_y+25,1,attitude,readout);

    bool boosting = flame > 1;
    instrument_text(panel_x+6,panel_y+38,1,"BOOST",boosting ? warm : dim);
    float boost = clamp((ship->speed-125)/185,0,1);
    for (int i = 0; i < 12; i++) {
        float level = clamp(boost*12-i,0,1);
        uint32_t color = mix_color(0x20333d,boosting ? warm : 0x6bb2bd,level);
        rect(panel_x+37+i*7,panel_y+38,5,4,color);
    }

    unsigned remaining = MISSILE_CAPACITY-ship->missiles_used;
    char ammo[12];
    snprintf(ammo,sizeof ammo,"%02u/%02u",remaining,(unsigned)MISSILE_CAPACITY);
    bool reloading = ship->reload_time > 0;
    instrument_text(panel_x+6,panel_y+49,1,reloading ? "RLD" : "MSL",
                    reloading || !remaining ? warm : dim);
    instrument_text(panel_x+27,panel_y+49,1,ammo,remaining ? readout : warm);
    for (unsigned i = 0; i < MISSILE_CAPACITY; i++) {
        float level = reloading ? clamp((1-ship->reload_time/reload_seconds)*MISSILE_CAPACITY-i,0,1)
                               : (float)(i < remaining);
        uint32_t color = mix_color(0x263542,reloading ? 0xffcc83 : 0x7dced7,level);
        rect(panel_x+58+(int)i*3,panel_y+50,2,3,color);
    }
    instrument_text(panel_x+103,panel_y+49,1,"L/R",dim);

    const int horizon_x = WIDTH-49, horizon_y = HEIGHT-52;
    hud_frame(horizon_x-37,horizon_y-37,75,78);
    draw_artificial_horizon(horizon_x,horizon_y,ship);
    snprintf(heading,sizeof heading,"HDG %03d",heading_degrees(atan2f(pose.forward.x,pose.forward.z)));
    instrument_text(horizon_x-17,horizon_y+34,1,heading,readout);
}

void draw_visor_hud(const Ship *ship, float flame)
{
    prepare_visor();
    visor_active = true;
    draw_flight_hud(ship,flame);
    visor_active = false;
}
