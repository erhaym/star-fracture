#include "internal.h"

JetPreset load_jet_preset(const char *path)
{
    FILE *file = path ? fopen(path,"rb") : NULL;
    if (!file) return JET_MARBLE;
    int preset = fgetc(file)-'0';
    fclose(file);
    return preset >= 0 && preset < JET_PRESET_COUNT ? (JetPreset)preset : JET_MARBLE;
}

bool save_jet_preset(const char *path, JetPreset preset)
{
    if (!path) return true;
    FILE *file = fopen(path,"wb");
    if (!file) return false;
    bool written = fputc('0'+preset,file) != EOF;
    return fclose(file) == 0 && written;
}
