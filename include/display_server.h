#ifndef NOVA_DISPLAY_SERVER_H
#define NOVA_DISPLAY_SERVER_H

#include <stdbool.h>
#include <stdint.h>

#include "limine.h"

#define DISPLAY_SERVER_MAX_WIDTH 1024u
#define DISPLAY_SERVER_MAX_HEIGHT 768u

bool display_server_init(struct limine_framebuffer *framebuffer);
uint32_t display_server_width(void);
uint32_t display_server_height(void);
void display_server_draw_pixel(uint32_t x, uint32_t y, uint32_t rgb);
void display_server_fill_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t rgb);
void display_server_scroll_up(uint32_t top, uint32_t bottom, uint32_t rows);
void display_server_present(void);

#endif
