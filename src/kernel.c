#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "display_server.h"
#include "font8x8_basic.h"
#include "limine.h"
#include "pci.h"

#define COLOR_BG       0x0b1220u
#define COLOR_PANEL    0x131f32u
#define COLOR_WHITE    0xe8eef7u
#define COLOR_MUTED    0x8fa1b8u
#define COLOR_TEAL     0x42d6c3u
#define COLOR_GREEN    0x72dc89u
#define COLOR_BLUE     0x75a7ffu
#define COLOR_ORANGE   0xffb86bu

#define CELL_WIDTH 8u
#define CELL_HEIGHT 16u
#define TERM_LEFT 32u
#define TERM_TOP 144u
#define FOOTER_HEIGHT 30u
#define INPUT_CAPACITY 96u
#define SNAKE_WIDTH 30u
#define SNAKE_HEIGHT 14u
#define SNAKE_MAX_LENGTH (SNAKE_WIDTH * SNAKE_HEIGHT)
#define PIT_DIVISOR 11932u
#define SNAKE_STEP_PIT_TICKS 240000u
#define NOTE_SLOT_COUNT 8u
#define NOTE_NAME_CAPACITY 24u
#define NOTE_TEXT_CAPACITY 2048u

__attribute__((used, section(".limine_requests")))
static volatile uint64_t limine_base_revision[] = LIMINE_BASE_REVISION(6);

__attribute__((used, section(".limine_requests")))
static volatile struct limine_framebuffer_request framebuffer_request = {
    .id = LIMINE_FRAMEBUFFER_REQUEST_ID,
    .revision = 0
};

__attribute__((used, section(".limine_requests_start")))
static volatile uint64_t limine_requests_start_marker[] = LIMINE_REQUESTS_START_MARKER;

__attribute__((used, section(".limine_requests_end")))
static volatile uint64_t limine_requests_end_marker[] = LIMINE_REQUESTS_END_MARKER;

static struct limine_framebuffer *framebuffer;
static uint32_t text_color = COLOR_WHITE;
static uint32_t cursor_x;
static uint32_t cursor_y;
static uint32_t input_limit;
static char command_line[INPUT_CAPACITY];
static size_t command_length;
static uint8_t snake_x[SNAKE_MAX_LENGTH];
static uint8_t snake_y[SNAKE_MAX_LENGTH];
static uint16_t snake_length;
static uint8_t apple_x;
static uint8_t apple_y;
static int snake_dx;
static int snake_dy;
static uint32_t snake_score;
static uint32_t snake_random_state;
static uint32_t snake_pit_elapsed;
static uint16_t snake_last_pit_count;
static bool snake_game_active;
static bool snake_game_over;
static bool snake_game_won;

struct note_file {
    bool used;
    char name[NOTE_NAME_CAPACITY];
    char text[NOTE_TEXT_CAPACITY];
    size_t length;
};

static struct note_file note_files[NOTE_SLOT_COUNT];
static bool editor_active;
static bool editor_dirty;
static bool editor_exit_pending;
static char editor_name[NOTE_NAME_CAPACITY];
static char editor_buffer[NOTE_TEXT_CAPACITY];
static char editor_message[48];
static size_t editor_length;

static void draw_shell(void);

static void halt_cpu(void) {
    for (;;) {
        __asm__ volatile ("cli; hlt" ::: "memory");
    }
}

static uint8_t inb(uint16_t port) {
    uint8_t value;
    __asm__ volatile ("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static void outb(uint16_t port, uint8_t value) {
    __asm__ volatile ("outb %0, %1" :: "a"(value), "Nd"(port));
}

static uint16_t read_pit_counter0(void) {
    outb(0x43u, 0x00u);
    uint8_t low = inb(0x40u);
    uint8_t high = inb(0x40u);
    return (uint16_t)((uint16_t)high << 8) | low;
}

static void configure_pit_counter0(void) {
    outb(0x43u, 0x34u);
    outb(0x40u, (uint8_t)(PIT_DIVISOR & 0xffu));
    outb(0x40u, (uint8_t)(PIT_DIVISOR >> 8));
}

static void wait_pit_ticks(uint32_t ticks) {
    uint16_t previous = read_pit_counter0();
    uint32_t elapsed = 0;

    while (elapsed < ticks) {
        uint16_t current = read_pit_counter0();
        if (current > previous) elapsed++;
        previous = current;
    }
}

static void draw_pixel(uint32_t x, uint32_t y, uint32_t rgb) {
    display_server_draw_pixel(x, y, rgb);
}

static void fill_rect(uint32_t x, uint32_t y, uint32_t width, uint32_t height, uint32_t color) {
    display_server_fill_rect(x, y, width, height, color);
}

static void draw_char_at(uint32_t x, uint32_t y, char value, uint32_t foreground, uint32_t background) {
    uint8_t character = (uint8_t)value;
    if (character > 127u) character = '?';

    const uint8_t *glyph = (const uint8_t *)font8x8_basic[character];
    for (uint32_t row = 0; row < 8; row++) {
        uint8_t bits = glyph[row];
        for (uint32_t column = 0; column < 8; column++) {
            uint32_t color = (bits & (uint8_t)(1u << column)) ? foreground : background;
            draw_pixel(x + column, y + row * 2u, color);
            draw_pixel(x + column, y + row * 2u + 1u, color);
        }
    }
}

static void draw_text_at(uint32_t x, uint32_t y, const char *text, uint32_t foreground, uint32_t background) {
    while (*text != '\0') {
        draw_char_at(x, y, *text, foreground, background);
        x += CELL_WIDTH;
        text++;
    }
}

static void draw_line(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, uint32_t color) {
    int dx = x1 >= x0 ? (int)(x1 - x0) : -(int)(x0 - x1);
    int dy = -(int)(y1 >= y0 ? y1 - y0 : y0 - y1);
    int sx = x0 < x1 ? 1 : -1;
    int sy = y0 < y1 ? 1 : -1;
    int error = dx + dy;

    if (x0 == x1 && y0 == y1) return;

    for (;;) {
        draw_pixel(x0, y0, color);
        if (x0 == x1 && y0 == y1) break;
        int twice_error = 2 * error;
        if (twice_error >= dy) {
            error += dy;
            x0 = (uint32_t)((int)x0 + sx);
        }
        if (twice_error <= dx) {
            error += dx;
            y0 = (uint32_t)((int)y0 + sy);
        }
    }
}

static void draw_boot_progress(uint32_t progress, const char *message) {
    uint32_t width = (uint32_t)display_server_width();
    uint32_t height = (uint32_t)display_server_height();
    uint32_t center_y = height / 2u;
    uint32_t logo_x = width / 2u - 32u;
    uint32_t logo_y = center_y - 92u;
    uint32_t bar_width = width > 544u ? 480u : width - 64u;
    uint32_t bar_x = (width - bar_width) / 2u;
    uint32_t bar_y = center_y + 58u;

    fill_rect(0, 0, width, height, COLOR_BG);
    fill_rect(0, 0, width, 3u, COLOR_TEAL);
    fill_rect(0, height - 3u, width, 3u, COLOR_PANEL);

    for (uint32_t i = 0; i < 8u; i++) {
        uint32_t x = (width * (i + 1u)) / 9u;
        uint32_t y = (height * ((i * 7u + 3u) % 11u + 1u)) / 13u;
        fill_rect(x, y, 2u, 2u, COLOR_PANEL);
    }

    fill_rect(logo_x - 12u, logo_y - 12u, 88u, 88u, COLOR_PANEL);
    fill_rect(logo_x - 10u, logo_y - 10u, 84u, 84u, COLOR_BG);
    draw_line(logo_x + 4u, logo_y + 62u, logo_x + 18u, logo_y + 20u, COLOR_TEAL);
    draw_line(logo_x + 18u, logo_y + 20u, logo_x + 43u, logo_y + 62u, COLOR_TEAL);
    draw_line(logo_x + 43u, logo_y + 62u, logo_x + 57u, logo_y + 20u, COLOR_TEAL);
    draw_line(logo_x + 5u, logo_y + 62u, logo_x + 19u, logo_y + 20u, COLOR_GREEN);
    draw_line(logo_x + 44u, logo_y + 62u, logo_x + 58u, logo_y + 20u, COLOR_GREEN);
    fill_rect(logo_x + 1u, logo_y + 69u, 6u, 2u, COLOR_TEAL);
    fill_rect(logo_x + 56u, logo_y + 12u, 6u, 2u, COLOR_ORANGE);

    draw_text_at(width / 2u - 28u, center_y - 16u, "NOVA OS", COLOR_WHITE, COLOR_BG);
    draw_text_at(width / 2u - 116u, center_y + 8u,
                 "A SMALL SYSTEM WITH ROOM TO GROW", COLOR_MUTED, COLOR_BG);
    fill_rect(bar_x, bar_y, bar_width, 8u, COLOR_PANEL);
    fill_rect(bar_x + 2u, bar_y + 2u, (bar_width - 4u) * progress / 100u, 4u, COLOR_TEAL);
    draw_text_at(bar_x, bar_y + 18u, "STARTING NOVA OS", COLOR_WHITE, COLOR_BG);
    draw_text_at(bar_x, bar_y + 36u, message, COLOR_MUTED, COLOR_BG);
    display_server_present();
}

static void run_boot_screen(void) {
    configure_pit_counter0();
    draw_boot_progress(12u, "INITIALIZING THE DISPLAY");
    wait_pit_ticks(6u);
    draw_boot_progress(46u, "PREPARING THE CONSOLE");
    wait_pit_ticks(6u);
    draw_boot_progress(78u, "STARTING THE SHELL");
    wait_pit_ticks(6u);
    draw_boot_progress(100u, "WELCOME TO NOVA OS");
    wait_pit_ticks(8u);
}

static uint32_t terminal_bottom(void) {
    if (display_server_height() <= FOOTER_HEIGHT + CELL_HEIGHT) {
        return (uint32_t)display_server_height();
    }
    return (uint32_t)display_server_height() - FOOTER_HEIGHT;
}

static void scroll_terminal(void) {
    uint32_t bottom = terminal_bottom();
    uint32_t amount = CELL_HEIGHT;

    if (bottom <= TERM_TOP + amount) {
        cursor_y = TERM_TOP;
        return;
    }

    display_server_scroll_up(TERM_TOP, bottom, amount);
    fill_rect(0, bottom - amount, display_server_width(), amount, COLOR_BG);
    cursor_y = bottom - amount;
}

static void terminal_newline(void) {
    cursor_x = TERM_LEFT;
    cursor_y += CELL_HEIGHT;
    if (cursor_y + CELL_HEIGHT > terminal_bottom()) {
        scroll_terminal();
    }
}

static void terminal_put(char value) {
    if (value == '\n') {
        terminal_newline();
        return;
    }
    if (value == '\r') {
        return;
    }

    uint32_t right_edge = (uint32_t)display_server_width() - 24u;
    if (cursor_x + CELL_WIDTH > right_edge) {
        terminal_newline();
    }

    draw_char_at(cursor_x, cursor_y, value, text_color, COLOR_BG);
    cursor_x += CELL_WIDTH;
}

static void terminal_write(const char *text) {
    while (*text != '\0') {
        terminal_put(*text++);
    }
}

static void terminal_line(const char *text) {
    terminal_write(text);
    terminal_put('\n');
}

static void clear_terminal(void) {
    uint32_t bottom = terminal_bottom();
    if (bottom > TERM_TOP) {
        fill_rect(0, TERM_TOP, (uint32_t)display_server_width(), bottom - TERM_TOP, COLOR_BG);
    }
    cursor_x = TERM_LEFT;
    cursor_y = TERM_TOP;
}

static bool text_equals(const char *left, const char *right) {
    while (*left != '\0' && *right != '\0') {
        char a = *left++;
        char b = *right++;
        if (a >= 'a' && a <= 'z') a = (char)(a - 'a' + 'A');
        if (b >= 'a' && b <= 'z') b = (char)(b - 'a' + 'A');
        if (a != b) return false;
    }
    return *left == '\0' && *right == '\0';
}

static bool text_starts_with(const char *text, const char *prefix) {
    while (*prefix != '\0') {
        char a = *text++;
        char b = *prefix++;
        if (a >= 'a' && a <= 'z') a = (char)(a - 'a' + 'A');
        if (b >= 'a' && b <= 'z') b = (char)(b - 'a' + 'A');
        if (a != b) return false;
    }
    return true;
}

static uint32_t snake_random(void) {
    uint32_t value = snake_random_state;
    value ^= value << 13;
    value ^= value >> 17;
    value ^= value << 5;
    if (value == 0) value = 0x6d2b79f5u;
    snake_random_state = value;
    return value;
}

static void terminal_write_number(uint32_t value) {
    char digits[10];
    uint32_t count = 0;

    do {
        digits[count++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value != 0 && count < sizeof(digits));

    while (count > 0) {
        terminal_put(digits[--count]);
    }
}

static void terminal_write_hex(uint32_t value, uint8_t digits) {
    static const char hex_digits[] = "0123456789ABCDEF";
    for (uint8_t index = 0; index < digits; index++) {
        uint8_t shift = (uint8_t)((digits - index - 1u) * 4u);
        terminal_put(hex_digits[(value >> shift) & 0x0fu]);
    }
}

static void show_pci_devices(void) {
    uint32_t count = pci_scan();

    text_color = COLOR_TEAL;
    terminal_line("PCI DEVICE INVENTORY");
    text_color = COLOR_MUTED;
    terminal_write("FOUND: ");
    terminal_write_number(count);
    terminal_put('\n');

    if (count == 0u) {
        terminal_line("NO CONVENTIONAL PCI DEVICES FOUND.");
        text_color = COLOR_WHITE;
        return;
    }

    terminal_line("BDF      VENDOR:DEVICE  CLASS:SUBCLASS");
    for (uint32_t index = 0; index < count; index++) {
        const struct pci_device_info *device = pci_device_at(index);
        if (device == 0) continue;

        text_color = COLOR_WHITE;
        terminal_write_hex(device->bus, 2u);
        terminal_put(':');
        terminal_write_hex(device->slot, 2u);
        terminal_put('.');
        terminal_write_hex(device->function, 1u);
        terminal_put(' ');
        terminal_write_hex(device->vendor_id, 4u);
        terminal_put(':');
        terminal_write_hex(device->device_id, 4u);
        terminal_put(' ');
        terminal_write_hex(device->class_code, 2u);
        terminal_put(':');
        terminal_write_hex(device->subclass, 2u);
        terminal_put('\n');
    }

    if (pci_inventory_truncated()) {
        text_color = COLOR_ORANGE;
        terminal_line("INVENTORY LIMITED TO 128 DEVICES.");
    }
    text_color = COLOR_WHITE;
}

static bool snake_place_apple(void) {
    uint32_t start = snake_random() % SNAKE_MAX_LENGTH;

    for (uint32_t offset = 0; offset < SNAKE_MAX_LENGTH; offset++) {
        uint32_t cell = (start + offset) % SNAKE_MAX_LENGTH;
        uint8_t x = (uint8_t)(cell % SNAKE_WIDTH);
        uint8_t y = (uint8_t)(cell / SNAKE_WIDTH);
        bool occupied = false;

        for (uint16_t i = 0; i < snake_length; i++) {
            if (snake_x[i] == x && snake_y[i] == y) {
                occupied = true;
                break;
            }
        }

        if (!occupied) {
            apple_x = x;
            apple_y = y;
            return true;
        }
    }

    return false;
}

static void draw_snake_game(void) {
    clear_terminal();

    text_color = COLOR_TEAL;
    terminal_write("SNEK  ");
    text_color = COLOR_WHITE;
    terminal_write("SCORE: ");
    terminal_write_number(snake_score);
    terminal_put('\n');

    text_color = COLOR_MUTED;
    terminal_line("ARROWS/WASD MOVE  |  @ APPLE  |  Q QUIT");

    text_color = COLOR_MUTED;
    terminal_put('+');
    for (uint32_t x = 0; x < SNAKE_WIDTH; x++) terminal_put('-');
    terminal_put('+');
    terminal_put('\n');

    for (uint32_t y = 0; y < SNAKE_HEIGHT; y++) {
        text_color = COLOR_MUTED;
        terminal_put('|');

        for (uint32_t x = 0; x < SNAKE_WIDTH; x++) {
            bool is_head = snake_x[0] == x && snake_y[0] == y;
            bool is_body = false;

            for (uint16_t i = 1; i < snake_length; i++) {
                if (snake_x[i] == x && snake_y[i] == y) {
                    is_body = true;
                    break;
                }
            }

            if (x == apple_x && y == apple_y && !snake_game_won) {
                text_color = COLOR_ORANGE;
                terminal_put('@');
            } else if (is_head) {
                text_color = COLOR_TEAL;
                terminal_put('O');
            } else if (is_body) {
                text_color = COLOR_GREEN;
                terminal_put('o');
            } else {
                text_color = COLOR_PANEL;
                terminal_put('.');
            }
        }

        text_color = COLOR_MUTED;
        terminal_line("|");
    }

    text_color = COLOR_MUTED;
    terminal_put('+');
    for (uint32_t x = 0; x < SNAKE_WIDTH; x++) terminal_put('-');
    terminal_put('+');
    terminal_put('\n');

    if (snake_game_over) {
        text_color = COLOR_ORANGE;
        terminal_write(snake_game_won ? "YOU WIN! R RESTART | Q QUIT" : "GAME OVER: R RESTART | Q QUIT");
    }

    text_color = COLOR_WHITE;
}

static void start_snake_game(void) {
    snake_length = 4;
    snake_x[0] = 17; snake_y[0] = 7;
    snake_x[1] = 16; snake_y[1] = 7;
    snake_x[2] = 15; snake_y[2] = 7;
    snake_x[3] = 14; snake_y[3] = 7;
    snake_dx = 1;
    snake_dy = 0;
    snake_score = 0;
    configure_pit_counter0();
    snake_random_state = 0x9e3779b9u ^ ((uint32_t)read_pit_counter0() << 16);
    if (snake_random_state == 0) snake_random_state = 0x6d2b79f5u;
    snake_pit_elapsed = 0;
    snake_last_pit_count = read_pit_counter0();
    snake_game_over = false;
    snake_game_won = false;
    snake_game_active = true;

    if (!snake_place_apple()) {
        snake_game_over = true;
        snake_game_won = true;
    }
    draw_snake_game();
}

static void change_snake_direction(int dx, int dy) {
    if (snake_length > 1 && dx == -snake_dx && dy == -snake_dy) return;
    snake_dx = dx;
    snake_dy = dy;
}

static void step_snake_game(void) {
    int next_x = (int)snake_x[0] + snake_dx;
    int next_y = (int)snake_y[0] + snake_dy;

    if (next_x < 0 || next_x >= (int)SNAKE_WIDTH
        || next_y < 0 || next_y >= (int)SNAKE_HEIGHT) {
        snake_game_over = true;
        draw_snake_game();
        return;
    }

    bool eating = (uint8_t)next_x == apple_x && (uint8_t)next_y == apple_y;
    for (uint16_t i = 0; i < snake_length; i++) {
        if (snake_x[i] == (uint8_t)next_x && snake_y[i] == (uint8_t)next_y
            && (eating || i + 1u < snake_length)) {
            snake_game_over = true;
            draw_snake_game();
            return;
        }
    }

    uint16_t last = eating ? snake_length : (uint16_t)(snake_length - 1u);
    for (uint16_t i = last; i > 0; i--) {
        snake_x[i] = snake_x[i - 1u];
        snake_y[i] = snake_y[i - 1u];
    }
    snake_x[0] = (uint8_t)next_x;
    snake_y[0] = (uint8_t)next_y;

    if (eating) {
        snake_length++;
        snake_score += 10u;
        if (!snake_place_apple()) {
            snake_game_over = true;
            snake_game_won = true;
        }
    }

    draw_snake_game();
}

static void update_snake_game(void) {
    if (!snake_game_active || snake_game_over) return;

    uint16_t current = read_pit_counter0();
    uint32_t elapsed = snake_last_pit_count >= current
        ? (uint32_t)(snake_last_pit_count - current)
        : (uint32_t)snake_last_pit_count + PIT_DIVISOR - current;
    snake_last_pit_count = current;
    snake_pit_elapsed += elapsed;

    if (snake_pit_elapsed >= SNAKE_STEP_PIT_TICKS) {
        snake_pit_elapsed %= SNAKE_STEP_PIT_TICKS;
        step_snake_game();
    }
}


static size_t string_length(const char *text) {
    size_t length = 0;
    while (text[length] != '\0') length++;
    return length;
}

static void copy_text(char *destination, const char *source, size_t capacity) {
    size_t index = 0;
    if (capacity == 0) return;
    while (index + 1u < capacity && source[index] != '\0') {
        destination[index] = source[index];
        index++;
    }
    destination[index] = '\0';
}

static int note_find(const char *name) {
    for (uint32_t i = 0; i < NOTE_SLOT_COUNT; i++) {
        if (note_files[i].used && text_equals(note_files[i].name, name)) {
            return (int)i;
        }
    }
    return -1;
}

static int note_empty_slot(void) {
    for (uint32_t i = 0; i < NOTE_SLOT_COUNT; i++) {
        if (!note_files[i].used) return (int)i;
    }
    return -1;
}

static void draw_editor_status(void) {
    fill_rect(32u, 100u, (uint32_t)display_server_width() - 64u, 34u, COLOR_BG);
    draw_text_at(32u, 100u, "DOCUMENT:", COLOR_MUTED, COLOR_BG);
    draw_text_at(112u, 100u, editor_name, COLOR_TEAL, COLOR_BG);

    const char *status = editor_message;
    if (editor_exit_pending) {
        status = "UNSAVED: CTRL+S SAVE / ESC AGAIN DISCARD";
    } else if (status[0] == '\0') {
        status = editor_dirty ? "UNSAVED CHANGES | CTRL+S TO SAVE"
                              : "SAVED IN RAM | CTRL+S TO SAVE AGAIN";
    }
    draw_text_at(32u, 118u, status, editor_dirty ? COLOR_ORANGE : COLOR_MUTED, COLOR_BG);
}

static void draw_editor_cursor(void) {
    if (cursor_y + CELL_HEIGHT <= terminal_bottom()
        && cursor_x + 7u <= (uint32_t)display_server_width()) {
        fill_rect(cursor_x, cursor_y + CELL_HEIGHT - 3u, 7u, 2u, COLOR_TEAL);
    }
}

static void draw_editor_screen(void) {
    fill_rect(0, 0, (uint32_t)display_server_width(), (uint32_t)display_server_height(), COLOR_BG);
    fill_rect(0, 0, (uint32_t)display_server_width(), 54u, COLOR_PANEL);
    fill_rect(0, 52u, (uint32_t)display_server_width(), 2u, COLOR_TEAL);
    fill_rect(0, (uint32_t)display_server_height() - FOOTER_HEIGHT,
              (uint32_t)display_server_width(), FOOTER_HEIGHT, COLOR_PANEL);

    draw_text_at(32u, 18u, "NOVA OS", COLOR_WHITE, COLOR_PANEL);
    draw_text_at(112u, 18u, "TEXT STUDIO", COLOR_TEAL, COLOR_PANEL);
    draw_text_at(32u, (uint32_t)display_server_height() - 22u,
                 "CTRL+S SAVE  |  CTRL+Q CLOSE  |  ESC CLOSE",
                 COLOR_MUTED, COLOR_PANEL);
    fill_rect(32u, 138u, (uint32_t)display_server_width() - 64u, 1u, COLOR_PANEL);

    draw_editor_status();
    cursor_x = TERM_LEFT;
    cursor_y = TERM_TOP;
    text_color = COLOR_WHITE;
    for (size_t i = 0; i < editor_length; i++) {
        terminal_put(editor_buffer[i]);
    }
    draw_editor_cursor();
}

static void show_files(void) {
    bool found = false;
    text_color = COLOR_TEAL;
    terminal_line("NOTES SAVED IN RAM:");
    text_color = COLOR_WHITE;
    for (uint32_t i = 0; i < NOTE_SLOT_COUNT; i++) {
        if (!note_files[i].used) continue;
        found = true;
        terminal_write(note_files[i].name);
        terminal_write("  (");
        terminal_write_number((uint32_t)note_files[i].length);
        terminal_line(" CHARACTERS)");
    }
    if (!found) {
        text_color = COLOR_MUTED;
        terminal_line("NO NOTES SAVED YET. USE EDIT NOTE.TXT.");
    }
    text_color = COLOR_MUTED;
    terminal_line("NOTES ARE KEPT IN MEMORY UNTIL REBOOT.");
    text_color = COLOR_WHITE;
}

static bool note_name_is_valid(const char *name) {
    size_t length = string_length(name);
    if (length == 0 || length >= NOTE_NAME_CAPACITY) return false;
    for (size_t i = 0; i < length; i++) {
        char value = name[i];
        if (!((value >= 'A' && value <= 'Z')
            || (value >= '0' && value <= '9')
            || value == '_' || value == '-' || value == '.')) {
            return false;
        }
    }
    return true;
}

static void start_editor(const char *name) {
    if (!note_name_is_valid(name)) {
        text_color = COLOR_ORANGE;
        terminal_line("USE A NAME WITH A-Z, 0-9, DOT, DASH, OR UNDERSCORE.");
        text_color = COLOR_WHITE;
        return;
    }

    copy_text(editor_name, name, sizeof(editor_name));
    for (size_t i = 0; editor_name[i] != '\0'; i++) {
        if (editor_name[i] >= 'a' && editor_name[i] <= 'z') {
            editor_name[i] = (char)(editor_name[i] - 'a' + 'A');
        }
    }

    int slot = note_find(editor_name);
    if (slot >= 0) {
        editor_length = note_files[slot].length;
        for (size_t i = 0; i <= editor_length; i++) {
            editor_buffer[i] = note_files[slot].text[i];
        }
        copy_text(editor_message, "OPENED FROM RAM", sizeof(editor_message));
    } else {
        editor_length = 0;
        editor_buffer[0] = '\0';
        copy_text(editor_message, "NEW NOTE - CTRL+S TO SAVE", sizeof(editor_message));
    }

    editor_dirty = false;
    editor_exit_pending = false;
    editor_active = true;
    draw_editor_screen();
}

static void save_editor(void) {
    int slot = note_find(editor_name);
    if (slot < 0) slot = note_empty_slot();
    if (slot < 0) {
        copy_text(editor_message, "RAM NOTE LIST IS FULL", sizeof(editor_message));
        draw_editor_status();
        return;
    }

    note_files[slot].used = true;
    copy_text(note_files[slot].name, editor_name, sizeof(note_files[slot].name));
    for (size_t i = 0; i <= editor_length; i++) {
        note_files[slot].text[i] = editor_buffer[i];
    }
    note_files[slot].length = editor_length;
    editor_dirty = false;
    editor_exit_pending = false;
    copy_text(editor_message, "NOTE SAVED TO RAM", sizeof(editor_message));
    draw_editor_status();
}

static void close_editor(void) {
    editor_active = false;
    editor_exit_pending = false;
    draw_shell();
}

static void request_editor_close(void) {
    if (editor_dirty && !editor_exit_pending) {
        editor_exit_pending = true;
        editor_message[0] = '\0';
        draw_editor_status();
        return;
    }
    close_editor();
}

static void show_help(void) {
    text_color = COLOR_MUTED;
    terminal_line("HELP      SHOW THIS COMMAND LIST");
    terminal_line("ABOUT     SHOW HOW NOVA OS WORKS");
    terminal_line("ECHO TXT  PRINT A MESSAGE");
    terminal_line("EDIT [NAME]  WRITE OR REOPEN A RAM NOTE");
    terminal_line("FILES     LIST NOTES SAVED IN RAM");
    terminal_line("TYPE NAME SHOW A SAVED NOTE");
    terminal_line("SNEK      PLAY SNAKE");
    terminal_line("COLOR X   SET TEXT COLOR: WHITE, GREEN, BLUE, OR ORANGE");
    terminal_line("PCI       LIST PCI DEVICES AND HARDWARE IDS");
    terminal_line("CLEAR     CLEAR THE SCREEN");
    terminal_line("REBOOT    RESTART THE COMPUTER");
    terminal_line("DISPLAY   SHOW DISPLAY SERVER STATUS");
    terminal_line("HALT      STOP THE SYSTEM");
    text_color = COLOR_WHITE;
}

static void reboot_system(void) {
    __asm__ volatile ("cli" ::: "memory");
    for (uint32_t attempt = 0; attempt < 1000000u; attempt++) {
        if ((inb(0x64u) & 0x02u) == 0) {
            outb(0x64u, 0xfeu);
            break;
        }
    }
    halt_cpu();
}

static void execute_command(char *line) {
    if (line[0] == '\0') return;

    if (text_equals(line, "HELP")) {
        show_help();
    } else if (text_equals(line, "ABOUT")) {
        text_color = COLOR_MUTED;
        terminal_line("NOVA OS IS A SMALL 64-BIT SCHOOL PROJECT.");
        terminal_line("LIMINE LOADS THE KERNEL, THEN THIS KERNEL DRAWS THE SCREEN.");
        terminal_line("A KERNEL DISPLAY SERVER BUFFERS THE SCREEN.");
        terminal_line("THE PROMPT READS KEYS FROM A PS/2-COMPATIBLE KEYBOARD.");
        terminal_line("PCI LISTS DEVICES; IT DOES NOT LOAD DRIVERS.");
        terminal_line("NOTES SAVE IN RAM AND RESET WHEN THE SYSTEM REBOOTS.");
        terminal_line("THERE IS NO DISK, NETWORK, OR MULTITASKING CODE YET.");
        text_color = COLOR_WHITE;
    } else if (text_equals(line, "DISPLAY")) {
        text_color = COLOR_TEAL;
        terminal_line("NOVA DISPLAY SERVER: ONLINE.");
        text_color = COLOR_MUTED;
        terminal_write("FRAMEBUFFER: ");
        terminal_write_number(display_server_width());
        terminal_put('X');
        terminal_write_number(display_server_height());
        terminal_put('\n');
        terminal_line("ONE FULL-SCREEN CLIENT; DIRTY-REGION PRESENT.");
        text_color = COLOR_WHITE;
    } else if (text_equals(line, "PCI")) {
        show_pci_devices();
    } else if (text_starts_with(line, "ECHO ")) {
        terminal_line(line + 5);
    } else if (text_equals(line, "ECHO")) {
        terminal_line("");
    } else if (text_equals(line, "SNEK")) {
        start_snake_game();
    } else if (text_equals(line, "FILES")) {
        show_files();
    } else if (text_equals(line, "EDIT") || text_starts_with(line, "EDIT ")) {
        const char *name = line + 4;
        while (*name == ' ') name++;
        if (*name == '\0') name = "NOTE.TXT";
        start_editor(name);
    } else if (text_starts_with(line, "TYPE ")) {
        const char *name = line + 5;
        while (*name == ' ') name++;
        int slot = note_find(name);
        if (slot < 0) {
            text_color = COLOR_ORANGE;
            terminal_line("NOTE NOT FOUND. TYPE FILES.");
        } else {
            text_color = COLOR_WHITE;
            terminal_write(note_files[slot].text);
            terminal_put('\n');
        }
    } else if (text_equals(line, "CLEAR")) {
        clear_terminal();
    } else if (text_starts_with(line, "COLOR ")) {
        const char *choice = line + 6;
        if (text_equals(choice, "GREEN")) {
            text_color = COLOR_TEAL;
            terminal_line("TEXT COLOR SET TO GREEN.");
        } else if (text_equals(choice, "BLUE")) {
            text_color = COLOR_BLUE;
            terminal_line("TEXT COLOR SET TO BLUE.");
        } else if (text_equals(choice, "ORANGE")) {
            text_color = COLOR_ORANGE;
            terminal_line("TEXT COLOR SET TO ORANGE.");
        } else if (text_equals(choice, "WHITE")) {
            text_color = COLOR_WHITE;
            terminal_line("TEXT COLOR SET TO WHITE.");
        } else {
            terminal_line("USE COLOR WHITE, GREEN, BLUE, OR ORANGE.");
        }
    } else if (text_equals(line, "REBOOT")) {
        text_color = COLOR_ORANGE;
        terminal_line("RESTARTING...");
        reboot_system();
    } else if (text_equals(line, "HALT")) {
        text_color = COLOR_ORANGE;
        terminal_line("SYSTEM HALTED. CLOSE THE VIRTUAL MACHINE TO EXIT.");
        halt_cpu();
    } else {
        text_color = COLOR_ORANGE;
        terminal_line("UNKNOWN COMMAND. TYPE HELP.");
        text_color = COLOR_WHITE;
    }
}

static void show_prompt(void) {
    text_color = COLOR_TEAL;
    terminal_write("NOVA> ");
    text_color = COLOR_WHITE;
}

static void close_snake_game(void) {
    snake_game_active = false;
    clear_terminal();
    text_color = COLOR_MUTED;
    terminal_line("SNEK CLOSED. TYPE SNEK TO PLAY AGAIN.");
    show_prompt();
}

static void handle_scancode(uint8_t code) {
    static bool shift_down;
    static bool caps_lock;
    static bool control_down;
    static bool extended_key;

    if (code == 0xe0u) {
        extended_key = true;
        return;
    }
    if (extended_key) {
        extended_key = false;
        if (snake_game_active && (code & 0x80u) == 0) {
            switch (code) {
                case 0x48u: change_snake_direction(0, -1); break;
                case 0x50u: change_snake_direction(0, 1); break;
                case 0x4bu: change_snake_direction(-1, 0); break;
                case 0x4du: change_snake_direction(1, 0); break;
                default: break;
            }
        }
        return;
    }

    if (snake_game_active) {
        if ((code & 0x80u) != 0) return;

        if (snake_game_over) {
            if (code == 0x13u || code == 0x1cu) {
                start_snake_game();
            } else if (code == 0x10u) {
                close_snake_game();
            }
            return;
        }

        switch (code) {
            case 0x11u: change_snake_direction(0, -1); break;
            case 0x1fu: change_snake_direction(0, 1); break;
            case 0x1eu: change_snake_direction(-1, 0); break;
            case 0x20u: change_snake_direction(1, 0); break;
            case 0x10u: close_snake_game(); break;
            default: break;
        }
        return;
    }

    if (code == 0x2au || code == 0x36u) {
        shift_down = true;
        return;
    }
    if (code == 0xaau || code == 0xb6u) {
        shift_down = false;
        return;
    }
    if (code == 0x1du) {
        control_down = true;
        return;
    }
    if (code == 0x9du) {
        control_down = false;
        return;
    }
    if (code == 0x3au) {
        caps_lock = !caps_lock;
        return;
    }
    if ((code & 0x80u) != 0) {
        return;
    }

    if (editor_active) {
        if (control_down) {
            if (code == 0x1fu) save_editor();
            else if (code == 0x10u) request_editor_close();
            return;
        }
        if (code == 0x01u) {
            request_editor_close();
            return;
        }
        if (code == 0x1cu) {
            if (editor_length + 1u < NOTE_TEXT_CAPACITY) {
                bool update_status = !editor_dirty || editor_exit_pending || editor_message[0] != '\0';
                editor_dirty = true;
                editor_exit_pending = false;
                editor_message[0] = '\0';
                if (update_status) draw_editor_status();
                fill_rect(cursor_x, cursor_y + CELL_HEIGHT - 3u, 7u, 2u, COLOR_BG);
                editor_buffer[editor_length++] = '\n';
                editor_buffer[editor_length] = '\0';
                terminal_put('\n');
                draw_editor_cursor();
            }
            return;
        }
        if (code == 0x0eu) {
            if (editor_length > 0) {
                editor_length--;
                editor_buffer[editor_length] = '\0';
                editor_dirty = true;
                editor_exit_pending = false;
                editor_message[0] = '\0';
                draw_editor_screen();
            }
            return;
        }
    } else {
        if (code == 0x1cu) {
            terminal_put('\n');
            command_line[command_length] = '\0';
            execute_command(command_line);
            command_length = 0;
            command_line[0] = '\0';
            if (!snake_game_active && !editor_active) show_prompt();
            return;
        }

        if (code == 0x0eu) {
            if (command_length > 0) {
                command_length--;
                command_line[command_length] = '\0';
                if (cursor_x >= TERM_LEFT + CELL_WIDTH) {
                    cursor_x -= CELL_WIDTH;
                    fill_rect(cursor_x, cursor_y, CELL_WIDTH, CELL_HEIGHT, COLOR_BG);
                }
            }
            return;
        }
    }

    char value = 0;
    bool letter = false;
    if (code >= 0x02u && code <= 0x0du) {
        static const char normal[] = "1234567890-=";
        static const char shifted[] = "!@#$%^&*()_+";
        value = shift_down ? shifted[code - 0x02u] : normal[code - 0x02u];
    } else if (code >= 0x10u && code <= 0x19u) {
        static const char row[] = "qwertyuiop";
        value = row[code - 0x10u]; letter = true;
    } else if (code >= 0x1eu && code <= 0x26u) {
        static const char row[] = "asdfghjkl";
        value = row[code - 0x1eu]; letter = true;
    } else if (code >= 0x2cu && code <= 0x32u) {
        static const char row[] = "zxcvbnm";
        value = row[code - 0x2cu]; letter = true;
    } else {
        switch (code) {
            case 0x27u: value = shift_down ? ':' : ';'; break;
            case 0x28u: value = shift_down ? '"' : '\''; break;
            case 0x29u: value = shift_down ? '~' : '`'; break;
            case 0x2bu: value = shift_down ? '|' : '\\'; break;
            case 0x33u: value = shift_down ? '<' : ','; break;
            case 0x34u: value = shift_down ? '>' : '.'; break;
            case 0x35u: value = shift_down ? '?' : '/'; break;
            case 0x39u: value = ' '; break;
            default: break;
        }
    }

    if (letter) {
        bool uppercase = shift_down != caps_lock;
        if (uppercase) value = (char)(value - 'a' + 'A');
    }

    if (editor_active) {
        if (value != 0 && editor_length + 1u < NOTE_TEXT_CAPACITY) {
            bool update_status = !editor_dirty || editor_exit_pending || editor_message[0] != '\0';
            editor_dirty = true;
            editor_exit_pending = false;
            editor_message[0] = '\0';
            if (update_status) draw_editor_status();
            fill_rect(cursor_x, cursor_y + CELL_HEIGHT - 3u, 7u, 2u, COLOR_BG);
            editor_buffer[editor_length++] = value;
            editor_buffer[editor_length] = '\0';
            terminal_put(value);
            draw_editor_cursor();
        }
        return;
    }

    if (value != 0 && command_length < input_limit && command_length + 1u < INPUT_CAPACITY) {
        if (value >= 'a' && value <= 'z') value = (char)(value - 'a' + 'A');
        command_line[command_length++] = value;
        command_line[command_length] = '\0';
        terminal_put(value);
    }
}

static void draw_shell(void) {
    fill_rect(0, 0, (uint32_t)display_server_width(), (uint32_t)display_server_height(), COLOR_BG);
    fill_rect(0, 0, (uint32_t)display_server_width(), 54u, COLOR_PANEL);
    fill_rect(0, 52u, (uint32_t)display_server_width(), 2u, COLOR_TEAL);
    fill_rect(0, (uint32_t)display_server_height() - FOOTER_HEIGHT,
              (uint32_t)display_server_width(), FOOTER_HEIGHT, COLOR_PANEL);

    draw_text_at(32u, 18u, "NOVA OS", COLOR_WHITE, COLOR_PANEL);
    draw_text_at(112u, 18u, "A TINY 64-BIT OPERATING SYSTEM", COLOR_MUTED, COLOR_PANEL);
    draw_text_at(32u, (uint32_t)display_server_height() - 22u,
                 "SCHOOL PROJECT  |  TYPE HELP  |  PS/2 KEYBOARD",
                 COLOR_MUTED, COLOR_PANEL);

    draw_text_at(32u, 78u, "SYSTEM READY", COLOR_TEAL, COLOR_BG);
    draw_text_at(32u, 102u, "WELCOME. TYPE HELP TO SEE WHAT YOU CAN DO.", COLOR_WHITE, COLOR_BG);

    cursor_x = TERM_LEFT;
    cursor_y = TERM_TOP;
    terminal_line("NOVA OS 0.1 - BOOTED SUCCESSFULLY");
    text_color = COLOR_MUTED;
    terminal_line("A small operating system made for a school project.");
    terminal_line("Try HELP, EDIT NOTE.TXT, FILES, COLOR BLUE, or SNEK.");
    terminal_put('\n');
    text_color = COLOR_WHITE;
    show_prompt();
}

void kmain(void) {
    if (!LIMINE_BASE_REVISION_SUPPORTED(limine_base_revision)) {
        halt_cpu();
    }

    if (framebuffer_request.response == NULL || framebuffer_request.response->framebuffer_count == 0) {
        halt_cpu();
    }

    framebuffer = framebuffer_request.response->framebuffers[0];
    if (framebuffer == NULL || framebuffer->memory_model != LIMINE_FRAMEBUFFER_RGB
        || framebuffer->bpp != 32 || framebuffer->width < 320u || framebuffer->height < 240u
        || !display_server_init(framebuffer)) {
        halt_cpu();
    }

    uint32_t width = (uint32_t)display_server_width();
    input_limit = width > 112u ? (width - 112u) / CELL_WIDTH : 1u;
    if (input_limit >= INPUT_CAPACITY) input_limit = INPUT_CAPACITY - 1u;

    run_boot_screen();
    draw_shell();

    for (;;) {
        if ((inb(0x64u) & 0x01u) != 0) {
            handle_scancode(inb(0x60u));
        }
        update_snake_game();
        display_server_present();
    }
}
