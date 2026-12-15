#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "display_server.h"

#define DISPLAY_SERVER_PIXEL_COUNT (DISPLAY_SERVER_MAX_WIDTH * DISPLAY_SERVER_MAX_HEIGHT)

static struct limine_framebuffer *scanout;
static uint32_t backbuffer[DISPLAY_SERVER_PIXEL_COUNT];
static uint32_t screen_width;
static uint32_t screen_height;
static bool dirty;
static uint32_t dirty_left;
static uint32_t dirty_top;
static uint32_t dirty_right;
static uint32_t dirty_bottom;

static bool valid_mask(uint8_t size, uint8_t shift) {
    return size > 0u && size <= 16u && (uint32_t)size + shift <= 32u;
}

static uint32_t color_channel(uint8_t value, uint8_t size, uint8_t shift) {
    uint32_t max_value = ((uint32_t)1u << size) - 1u;
    return ((uint32_t)value * max_value / 255u) << shift;
}

static uint32_t pack_color(uint32_t rgb) {
    uint8_t red = (uint8_t)(rgb >> 16);
    uint8_t green = (uint8_t)(rgb >> 8);
    uint8_t blue = (uint8_t)rgb;

    return color_channel(red, scanout->red_mask_size, scanout->red_mask_shift)
         | color_channel(green, scanout->green_mask_size, scanout->green_mask_shift)
         | color_channel(blue, scanout->blue_mask_size, scanout->blue_mask_shift);
}

static void mark_dirty(uint32_t x, uint32_t y, uint32_t width, uint32_t height) {
    if (width == 0u || height == 0u) return;

    uint32_t right = x + width;
    uint32_t bottom = y + height;
    if (!dirty) {
        dirty = true;
        dirty_left = x;
        dirty_top = y;
        dirty_right = right;
        dirty_bottom = bottom;
        return;
    }

    if (x < dirty_left) dirty_left = x;
    if (y < dirty_top) dirty_top = y;
    if (right > dirty_right) dirty_right = right;
    if (bottom > dirty_bottom) dirty_bottom = bottom;
}

bool display_server_init(struct limine_framebuffer *framebuffer) {
    if (framebuffer == NULL || framebuffer->address == NULL
        || framebuffer->memory_model != LIMINE_FRAMEBUFFER_RGB
        || framebuffer->bpp != 32u
        || framebuffer->width == 0u || framebuffer->height == 0u
        || framebuffer->width > DISPLAY_SERVER_MAX_WIDTH
        || framebuffer->height > DISPLAY_SERVER_MAX_HEIGHT
        || framebuffer->pitch < framebuffer->width * 4u
        || !valid_mask(framebuffer->red_mask_size, framebuffer->red_mask_shift)
        || !valid_mask(framebuffer->green_mask_size, framebuffer->green_mask_shift)
        || !valid_mask(framebuffer->blue_mask_size, framebuffer->blue_mask_shift)) {
        return false;
    }

    scanout = framebuffer;
    screen_width = (uint32_t)framebuffer->width;
    screen_height = (uint32_t)framebuffer->height;
    dirty = false;

    for (uint32_t y = 0; y < screen_height; y++) {
        for (uint32_t x = 0; x < screen_width; x++) {
            backbuffer[(size_t)y * DISPLAY_SERVER_MAX_WIDTH + x] = 0u;
        }
    }

    mark_dirty(0u, 0u, screen_width, screen_height);
    return true;
}

uint32_t display_server_width(void) {
    return screen_width;
}

uint32_t display_server_height(void) {
    return screen_height;
}

void display_server_draw_pixel(uint32_t x, uint32_t y, uint32_t rgb) {
    if (scanout == NULL || x >= screen_width || y >= screen_height) return;

    backbuffer[(size_t)y * DISPLAY_SERVER_MAX_WIDTH + x] = pack_color(rgb);
    mark_dirty(x, y, 1u, 1u);
}

void display_server_fill_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t rgb) {
    if (scanout == NULL || x >= screen_width || y >= screen_height
        || width == 0u || height == 0u) {
        return;
    }

    if (width > screen_width - x) width = screen_width - x;
    if (height > screen_height - y) height = screen_height - y;
    uint32_t pixel = pack_color(rgb);

    for (uint32_t row = y; row < y + height; row++) {
        size_t offset = (size_t)row * DISPLAY_SERVER_MAX_WIDTH + x;
        for (uint32_t column = 0; column < width; column++) {
            backbuffer[offset + column] = pixel;
        }
    }
    mark_dirty(x, y, width, height);
}

void display_server_scroll_up(uint32_t top, uint32_t bottom, uint32_t rows) {
    if (scanout == NULL || top >= screen_height || bottom <= top || rows == 0u) return;
    if (bottom > screen_height) bottom = screen_height;

    uint32_t region_height = bottom - top;
    if (rows > region_height) rows = region_height;

    for (uint32_t y = top; y + rows < bottom; y++) {
        size_t destination = (size_t)y * DISPLAY_SERVER_MAX_WIDTH;
        size_t source = (size_t)(y + rows) * DISPLAY_SERVER_MAX_WIDTH;
        for (uint32_t x = 0; x < screen_width; x++) {
            backbuffer[destination + x] = backbuffer[source + x];
        }
    }

    uint32_t clear_top = bottom - rows;
    for (uint32_t y = clear_top; y < bottom; y++) {
        size_t offset = (size_t)y * DISPLAY_SERVER_MAX_WIDTH;
        for (uint32_t x = 0; x < screen_width; x++) {
            backbuffer[offset + x] = 0u;
        }
    }
    mark_dirty(0u, top, screen_width, region_height);
}

void display_server_present(void) {
    if (scanout == NULL || !dirty) return;

    for (uint32_t y = dirty_top; y < dirty_bottom; y++) {
        uint8_t *row = (uint8_t *)scanout->address + (size_t)y * (size_t)scanout->pitch;
        uint32_t *destination = (uint32_t *)row;
        size_t source = (size_t)y * DISPLAY_SERVER_MAX_WIDTH;
        for (uint32_t x = dirty_left; x < dirty_right; x++) {
            destination[x] = backbuffer[source + x];
        }
    }

    dirty = false;
}
