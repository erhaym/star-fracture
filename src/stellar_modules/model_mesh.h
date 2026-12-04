#ifndef STELLAR_MODEL_MESH_H
#define STELLAR_MODEL_MESH_H

#include "internal.h"

void ship_face(Camera cam, Vec a, Vec b, Vec c, uint32_t color);
void aircraft_quad(Camera cam, Camera pose, Vec a, Vec b, Vec c, Vec d, uint32_t color);
void aircraft_panel(Camera cam, Camera pose, const Vec corners[4],
                    Vec thickness, uint32_t color);
Vec aircraft_ring(Vec center, float rx, float ry, float angle);
void draw_hostile_fighter(Camera cam, Camera pose, float bank, float time);

#endif
