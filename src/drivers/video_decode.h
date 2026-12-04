/* DESCRIPTION: E93 Video Mode Decoding Header File
 * AUTHOR: Erdem Ersoy (eersoy93)
 * COPYRIGHT: Copyright (c) 2026 Erdem Ersoy (eersoy93).
 * LICENSE: Licensed with MIT License. See LICENSE file for details.
 */

#ifndef VIDEO_DECODE_H
#define VIDEO_DECODE_H

#include "../libc/boolean.h"

#include <stdint.h>

// The pure part of the video drivers: the mode list, the VESA BIOS
// Extensions (VBE) information blocks, the 8514/A and XGA status values,
// the EGA information, the MDA, CGA, EGA, MCGA, Hercules, Olivetti and
// Plantronics ColorPlus modes, the commands of the IBM PGC and the console colors. Nothing here touches the hardware, so the host
// unit tests can check it.

// The video devices, in the order that VIDMODE lists them
#define VIDEO_DEVICE_VGA    0
#define VIDEO_DEVICE_SVGA   1   // VBE through the video BIOS
#define VIDEO_DEVICE_8514   2   // IBM 8514/A and compatibles
#define VIDEO_DEVICE_XGA    3   // IBM XGA (Micro Channel)
#define VIDEO_DEVICE_EGA    4   // Without a VGA: the modes are set by the video BIOS
#define VIDEO_DEVICE_CGA    5
#define VIDEO_DEVICE_MDA    6
#define VIDEO_DEVICE_PGC    7   // IBM Professional Graphics Controller, beside its CGA emulation
#define VIDEO_DEVICE_MCGA   8   // IBM MCGA (without a VGA): the modes are set by the video BIOS
#define VIDEO_DEVICE_HERCULES 9 // Hercules Graphics Card (Plus) and InColor Card, in place of an MDA
#define VIDEO_DEVICE_OLIVETTI 10 // Olivetti M24 (AT&T 6300) video and the OGC, in place of a CGA
#define VIDEO_DEVICE_COUNT  11

// The largest text console: 1280x1024 with 8x16 characters. The screen
// driver keeps two arrays of this many cells (4 bytes each).
#define VIDEO_CONSOLE_COLS_LIMIT 160
#define VIDEO_CONSOLE_ROWS_LIMIT 64

// The graphics modes that the console uses
#define VIDEO_WIDTH_MIN     320
#define VIDEO_HEIGHT_MIN    200
#define VIDEO_WIDTH_LIMIT   1280
#define VIDEO_HEIGHT_LIMIT  1024

// How the console is drawn in a mode
#define VIDEO_MODEL_TEXT       0  // Character and attribute pairs
#define VIDEO_MODEL_PLANAR     1  // VGA bit planes at 0xA0000, 8 pixels per byte
#define VIDEO_MODEL_CHAIN4     2  // One byte per pixel at 0xA0000 (VGA mode 13h)
#define VIDEO_MODEL_UNCHAINED  3  // VGA Mode X and Mode Y
#define VIDEO_MODEL_PACKED     4  // Packed pixels or direct color in a framebuffer
#define VIDEO_MODEL_ENGINE     5  // The 8514/A drawing engine (no framebuffer)
#define VIDEO_MODEL_COMMANDS   6  // Drawing commands to the IBM PGC (no framebuffer)

// Flags of a mode
#define VIDEO_FLAG_MONO        0x01  // Two levels: black and white
#define VIDEO_FLAG_GRAY        0x02  // The colors are shown as grays
#define VIDEO_FLAG_LINEAR      0x04  // A linear framebuffer (VBE 2.0)
#define VIDEO_FLAG_INTERLACED  0x08
#define VIDEO_FLAG_LSB_FIRST   0x10  // 1 and 4 bits per pixel: the first pixel in the low bits
#define VIDEO_FLAG_BANKED      0x20  // A 64 KB window with banks (XGA)
#define VIDEO_FLAG_LINE_BANKS  0x40  // The scan lines are in banks 8 KB apart (video_line_banks())
#define VIDEO_FLAG_TWO_PLANES  0x80  // Two planes 16 KB apart, each with half of the bits (ColorPlus)

// The bit fields of a direct color pixel
struct video_pixel_format
{
    uint8_t red_size;
    uint8_t red_position;
    uint8_t green_size;
    uint8_t green_position;
    uint8_t blue_size;
    uint8_t blue_position;
};

struct video_mode
{
    uint8_t device;          // VIDEO_DEVICE_
    uint8_t model;           // VIDEO_MODEL_
    uint8_t flags;           // VIDEO_FLAG_
    uint8_t bpp;             // Bits per pixel, 0 in text modes; 15 is 16 with 5 green bits
    uint16_t width;          // Pixels, or columns in text modes
    uint16_t height;         // Pixels, or rows in text modes
    uint8_t cols;            // The text console
    uint8_t rows;
    uint8_t char_height;     // 8, 14 or 16
    uint16_t id;             // The VGA table index, the VBE mode number, the 8514/A or XGA table
                             // index, or the BIOS mode number of an EGA, CGA, MDA, MCGA,
                             // Hercules or Olivetti mode (0 for the Hercules graphics mode)
    uint32_t address;        // The framebuffer, window or text memory
    uint32_t pitch;          // Bytes per scan line, or per text row
    struct video_pixel_format format;
};

// The modes of all devices, numbered from 0 in this order, the modes of
// each device together and in the order of VIDEO_DEVICE_
#define VIDEO_MODE_LIMIT      96
#define VIDEO_VBE_MODE_LIMIT  64   // The most VBE modes that are kept

struct video_mode_list
{
    uint16_t count;
    struct video_mode modes[VIDEO_MODE_LIMIT];
};

void video_list_clear(struct video_mode_list * list);

// Adds a mode at the end; FALSE if the list is full
boolean video_list_add(struct video_mode_list * list, const struct video_mode * mode);

// The number of the first mode of the device and how many it has (the
// first is list->count if it has none)
uint16_t video_list_first(const struct video_mode_list * list, uint8_t device);
uint16_t video_list_device_count(const struct video_mode_list * list, uint8_t device);

// Sets the text console of a graphics mode: 8x16 characters from 400
// lines up, 8x8 below
void video_set_console_size(struct video_mode * mode);

// How many banks the scan lines of a mode are in, line y in bank y % n,
// 8 KB apart: 1 without VIDEO_FLAG_LINE_BANKS, 2 with 200 lines (CGA) and
// 4 with more (Hercules and Olivetti)
uint8_t video_line_banks(const struct video_mode * mode);

// Writes "80x25 text" or "640x480". Needs 16 bytes.
void video_format_resolution(const struct video_mode * mode, char text[16]);

// Writes the colors of a mode: "monochrome", "16 colors", "256 grays",
// "64K colors" and so on. Needs 16 bytes.
void video_format_colors(const struct video_mode * mode, char text[16]);

// The console colors (the 16 text mode colors) as 0xRRGGBB
uint32_t video_color_rgb(uint8_t color);

// The gray level of a console color, 0 for black and at least 0x40 for
// the others, so that every color stays visible
uint8_t video_color_gray(uint8_t color);

// What the first 16 palette entries get: the console colors, their grays,
// or black and white (entry 0 black, the others white) for modes with two
// levels, whose pixels are 0 or 1 (or 0Fh)
#define VIDEO_PALETTE_COLOR  0
#define VIDEO_PALETTE_GRAY   1
#define VIDEO_PALETTE_MONO   2

// The palette style of a mode: mono_display shows colors as grays
uint8_t video_palette_style(const struct video_mode * mode, boolean mono_display);

// The 0xRRGGBB of a palette entry (0-15) in the style
uint32_t video_palette_rgb(uint8_t entry, uint8_t style);

// The pixel value of a console color in a mode: the palette index (the
// first 16 entries have the console colors), or the direct color value
uint32_t video_color_value(uint8_t color, const struct video_mode * mode);

// The attribute of a cell in a mode with two levels: a colored background
// shows the cell in reverse, other colors are white on black
uint8_t video_mono_attribute(uint8_t attribute);

// The pixel value (0-3) of a console color in the CGA 320x200 mode with
// palette 1: black, light cyan, light magenta and white. Blue, green and
// cyan colors become cyan, red, magenta and brown ones magenta, and the
// grays, yellow and white become white.
uint8_t video_cga_color(uint8_t color);

// The attribute of a cell in the CGA 320x200 mode: when the foreground
// and the background colors differ but get the same pixel value, the
// foreground becomes black (or white on black), so that the text stays
// readable
uint8_t video_cga_attribute(uint8_t attribute);

// Clips a rectangle to a screen of width x height pixels: the left and top
// edges may be negative. Returns FALSE when nothing of it is left.
boolean video_clip_rect(int32_t * x, int32_t * y, int32_t * width, int32_t * height, uint16_t screen_width,
                        uint16_t screen_height);

// How many of the console colors a graphics mode shows apart: 2 with two
// levels, 4 in the CGA 320x200 mode, otherwise 16
uint8_t video_color_count(const struct video_mode * mode);


// VESA BIOS Extensions

// The controller information of function 4F00h (512 bytes)
#define VBE_CONTROLLER_INFO_SIZE 512
#define VBE_MODE_INFO_SIZE 256

struct vbe_controller
{
    uint16_t version;        // 0x0300 is 3.0
    uint32_t capabilities;
    uint32_t memory_kb;      // The video memory
    uint32_t oem_string;     // Linear addresses of what the far pointers point to
    uint32_t mode_list;
    uint32_t vendor_name;    // VBE 2.0 and later, otherwise 0
    uint32_t product_name;
    uint32_t product_revision;
};

// The linear address of a real mode far pointer (segment:offset)
uint32_t vbe_far_to_linear(uint32_t far_pointer);

// Reads the controller information; FALSE without the "VESA" signature
boolean vbe_decode_controller(const uint8_t * block, struct vbe_controller * controller);

// Writes "3.0". Needs 8 bytes.
void vbe_format_version(uint16_t version, char text[8]);

// Copies a string of the BIOS, at most available bytes of it, as printable
// ASCII (other bytes become '?'), and without the spaces at its end
void vbe_copy_string(const uint8_t * source, uint32_t available, char * text, uint32_t size);

// Why vbe_decode_mode() did not take a mode
#define VBE_MODE_USABLE       0
#define VBE_MODE_UNSUPPORTED  1  // Not supported with this memory or monitor
#define VBE_MODE_TOO_SMALL    2
#define VBE_MODE_TOO_LARGE    3
#define VBE_MODE_NO_ACCESS    4  // No linear framebuffer and no window that holds it
#define VBE_MODE_FORMAT       5  // A memory model or pixel size that the console does not draw

// Reads the mode information of function 4F01h (256 bytes) of the mode
// number for a BIOS of the VBE version. Fills the mode and returns
// VBE_MODE_USABLE if the console can use it: text modes; graphics modes
// with a linear framebuffer (VBE 2.0) and 1, 4, 8, 15, 16, 24 or 32 bits
// per pixel; and 1 and 4 bit planar modes whose planes fit in a 64 KB
// window at 0xA0000. Graphics modes are from 320x200 to 1280x1024.
uint8_t vbe_decode_mode(const uint8_t * info, uint16_t number, uint16_t version, struct video_mode * mode);

// Inserts a mode into modes (count of them, at most limit), which are
// sorted text modes first and then by width, height and bits per pixel.
// A mode like one that is there already is left out. When the array is
// full, the last mode is dropped for a mode that sorts before it.
// Returns FALSE if the mode was left out.
boolean vbe_insert_mode(struct video_mode * modes, uint16_t * count, uint16_t limit, const struct video_mode * mode);


// IBM 8514/A

struct ibm8514_info
{
    uint8_t monitor_id;      // Bits 4-6 of the subsystem status register
    boolean eight_planes;    // 1 MB of video memory: 256 colors
    boolean mono;            // A monochrome monitor: grays
    boolean high_resolution; // A monitor for 1024x768 (or an unknown one)
};

// Reads the subsystem status register (42E8h)
void ibm8514_decode_status(uint16_t status, struct ibm8514_info * info);

// The name of the monitor, such as "IBM 8514", or "unknown"
char * ibm8514_monitor_name(uint8_t monitor_id);

// The modes: 640x480 and 1024x768 (interlaced) with 16 or 256 colors.
// Returns how many were written (at most 2).
uint8_t ibm8514_build_modes(const struct ibm8514_info * info, struct video_mode * modes);

#define IBM8514_MODE_640x480   0
#define IBM8514_MODE_1024x768  1


// IBM XGA

#define XGA_ADAPTER_ID_FIRST  0x8FD8
#define XGA_ADAPTER_ID_LAST   0x8FDB
#define XGA2_ADAPTER_ID       0x8FDA   // The XGA-2; the others are the XGA (XGA-1)

struct xga_info
{
    uint16_t adapter_id;
    boolean xga2;            // An XGA-2 (adapter ID 8FDAh), which always has 1 MB
    boolean isa;             // An ISA card, such as the INMOS XGA, not a Micro Channel one
    uint8_t instance;        // POS register 2, bits 1-3
    uint16_t io_base;        // 2100h + 10h * instance
    uint8_t monitor_id;      // Display controller register 52h, bits 0-3
    uint16_t memory_kb;      // 512 or 1024
    boolean mono;            // A monochrome monitor
    boolean high_resolution; // A monitor for 1024x768 (or an unknown one)
};

// Whether the adapter ID is that of an XGA or an XGA-2
boolean xga_adapter_id_ok(uint16_t adapter_id);

// Reads the adapter ID and POS register 2 of a Micro Channel slot (or of
// the POS registers that an ISA card has at the same ports). Returns
// FALSE if it is not an enabled XGA. Sets isa to FALSE.
boolean xga_decode_pos(uint16_t adapter_id, uint8_t pos2, struct xga_info * info);

// The name of the adapter: "XGA" or "XGA-2", with "INMOS " before it for
// an ISA card
char * xga_adapter_name(const struct xga_info * info);

// Reads the monitor ID and the memory configuration register (00h). An
// XGA-2 has 1 MB whatever the register says.
void xga_decode_display(uint8_t monitor_id, uint8_t memory_config, struct xga_info * info);

// The name of the monitor, such as "IBM 8515", or "unknown"
char * xga_monitor_name(uint8_t monitor_id);

// The modes that fit the memory and the monitor: 640x480 and 1024x768
// (interlaced) with 4 and 8 bits per pixel. Returns how many were written
// (at most XGA_MODE_LIMIT). The id of a mode is its index in this order:
// 640x480 with 4 and 8 bits, then 1024x768 with 4 and 8. There are no
// modes of 1 bit per pixel: 86Box draws an XGA (and the INMOS XGA) only
// with 4, 8 or 16 bits per pixel, and shows nothing in them.
#define XGA_MODE_LIMIT 4
uint8_t xga_build_modes(const struct xga_info * info, struct video_mode * modes);


// IBM EGA, CGA and MDA (without a VGA). Their modes are set by the video
// BIOS (INT 10h, AH = 00h), and the console draws into their memory.

struct ega_info
{
    uint16_t memory_kb;      // 64, 128, 192 or 256
    boolean mono;            // A monochrome display (IBM 5151)
    boolean high_resolution; // An Enhanced Color Display with 350 lines (IBM 5154)
    uint8_t switches;        // The configuration switches, 0-0Bh
};

// Reads what the EGA BIOS gives back for INT 10h, AH = 12h, BL = 10h: BX
// (BH: 1 for a monochrome display, BL: the memory in 64 KB units less one)
// and CX (CL: the switches). Returns FALSE without an EGA BIOS, which
// leaves BL at 10h.
boolean ega_decode_info(uint16_t bx, uint16_t cx, struct ega_info * info);

// The name of the display: "Enhanced Color Display", "Color Display" or
// "Monochrome Display"
char * ega_display_name(const struct ega_info * info);

// The modes of an EGA: on a color display 40x25 and 80x25 text (modes 01h
// and 03h), 320x200 and 640x200 with 16 colors (0Dh and 0Eh) and, on an
// Enhanced Color Display with 128 KB or more, 640x350 with 16 colors
// (10h); on a monochrome display 80x25 text (07h). Returns how many were
// written (at most EGA_MODE_LIMIT).
#define EGA_MODE_LIMIT 5
uint8_t ega_build_modes(const struct ega_info * info, struct video_mode * modes);

// The modes of a CGA: 40x25 and 80x25 text (modes 01h and 03h), 320x200
// with 4 colors (04h) and 640x200 with 2 (06h). Returns 4.
#define CGA_MODE_LIMIT 4
uint8_t cga_build_modes(struct video_mode * modes);

// The mode of an MDA: 80x25 monochrome text (mode 07h). Returns 1.
uint8_t mda_build_modes(struct video_mode * modes);


// IBM MCGA (Multi-Color Graphics Array, the PS/2 Models 25 and 30): the
// CGA modes with 400 lines, 640x480 with 2 colors (mode 11h) and 320x200
// with 256 (13h), both with one plane at 0xA0000, and the DAC of the VGA.
// Its other registers are not those of the VGA, so the video BIOS sets
// its modes.

#define MCGA_DISPLAY_MONO   0x0B  // Display codes of INT 10h, AX = 1A00h
#define MCGA_DISPLAY_COLOR  0x0C

// Reads what the BIOS gives back for INT 10h, AX = 1A00h: AL is 1Ah if it
// has the function, and BL the code of the active display. Returns FALSE
// unless it is an MCGA; mono tells whether its display is monochrome.
boolean mcga_decode_display(uint16_t ax, uint16_t bx, boolean * mono);

// The modes of an MCGA: 40x25 and 80x25 text with 8x16 characters (modes
// 01h and 03h), 320x200 with 4 colors (04h), 640x200 and 640x480 with 2
// (06h and 11h) and 320x200 with 256 (13h). Returns MCGA_MODE_LIMIT.
#define MCGA_MODE_LIMIT 6
uint8_t mcga_build_modes(struct video_mode * modes);


// Hercules Graphics Card, Graphics Card Plus and InColor Card: an MDA with
// 64 KB (256 KB in four planes on the InColor) and a 720x348 graphics
// mode, which the BIOS does not know. Its scan lines are in four banks at
// 0xB0000, 90 bytes each. On the InColor a byte written to the memory
// sets its 8 pixels in all planes: set bits to the foreground color of the
// read/write color register, the others to the background color.

#define HERCULES_NONE       0   // The kinds of card
#define HERCULES_GRAPHICS   1
#define HERCULES_PLUS       2
#define HERCULES_INCOLOR    3

// The kind of card from the identification bits (4-6) of its status
// register (3BAh): 001b for the Plus, 101b for the InColor
uint8_t hercules_decode_id(uint8_t status);

// "Hercules Graphics Card", "Hercules Graphics Card Plus" or "Hercules
// InColor Card"
char * hercules_card_name(uint8_t card);

// The modes: 80x25 monochrome text (BIOS mode 07h) and 720x348 graphics,
// monochrome or with 16 colors on the InColor. Returns
// HERCULES_MODE_LIMIT.
#define HERCULES_MODE_LIMIT 2
uint8_t hercules_build_modes(uint8_t card, struct video_mode * modes);


// Olivetti M24 and AT&T 6300 video, and the Olivetti Graphics Card (OGC):
// a CGA with 32 KB, characters of 16 scan lines on a 400-line display and
// a 640x400 mode with 2 colors (mode 40h of the M24 BIOS), which is BIOS
// mode 06h with bit 0 of the control register (3DEh) set. Its scan lines
// are in four banks at 0xB8000. Bits 4-5 of its status register (3DAh)
// are 10b with a color display, which a CGA does not give.

#define OLIVETTI_CONTROL_PORT  0x3DE
#define OLIVETTI_CONTROL_400   0x01  // 640x400 graphics
#define OLIVETTI_MODE_400      0x40

// Whether the status register (3DAh) is that of an Olivetti card with a
// color display
boolean olivetti_decode_status(uint8_t status);

// The modes: 40x25 and 80x25 text (modes 01h and 03h), 320x200 with 4
// colors (04h), 640x200 with 2 (06h) and 640x400 with 2 (40h). Returns
// OLIVETTI_MODE_LIMIT.
#define OLIVETTI_MODE_LIMIT 5
uint8_t olivetti_build_modes(struct video_mode * modes);


// Plantronics ColorPlus: a CGA with 32 KB, whose two extra modes are BIOS
// mode 04h with its mode register (3DDh) set. Their id is the BIOS mode
// with the value of 3DDh in the high byte. Each plane is laid out like the
// memory of a CGA graphics mode, with half of the bits of a pixel.

#define COLORPLUS_MODE_PORT   0x3DD
#define COLORPLUS_320x200x16  0x10    // Bits of the mode register
#define COLORPLUS_640x200x4   0x20
#define COLORPLUS_PLANE_SIZE  0x4000  // The second plane is at 0xBC000

// The modes: 320x200 with 16 colors and 640x200 with 4 (the colors of
// the CGA's 320x200 mode with palette 1). Returns COLORPLUS_MODE_LIMIT.
#define COLORPLUS_MODE_LIMIT 2
uint8_t colorplus_build_modes(struct video_mode * modes);

// The bits of a pixel value (the console color with 4 bits per pixel, or
// 0-3 with 2) in a plane (0 at 0xB8000, 1 at 0xBC000): with 16 colors the
// first plane has red and green and the second blue and intensity, two
// bits each; with 4 colors each plane has one bit, the first the low one
uint8_t colorplus_plane_bits(uint8_t value, uint8_t bpp, uint8_t plane);


// IBM Professional Graphics Controller (PGC). The host writes commands
// into a FIFO of the shared memory at 0xC6000, here in its hexadecimal
// form. The screen is 640x480 with 256 colors; its row 0 is at the bottom.

#define PGC_WIDTH   640
#define PGC_HEIGHT  480

// The longest command that the encoders write
#define PGC_COMMAND_LIMIT 16

// The command bytes that switch the PGC to hexadecimal commands ("CX ");
// they are taken in both forms
#define PGC_HEX_MODE_COMMAND "CX "

// The mode of the PGC: 640x480 with 16 of its colors, 80x30 characters
void pgc_build_mode(struct video_mode * mode);

// The commands, written to out; each returns its length in bytes.
// DISPLA: 0 shows the PGC's own screen, 1 that of the CGA emulation.
uint8_t pgc_encode_display(uint8_t cga, uint8_t * out);

// CLEARS: the whole screen in a color
uint8_t pgc_encode_clear(uint8_t color, uint8_t * out);

// LUT: a palette entry from 0xRRGGBB (4 bits a component on the PGC)
uint8_t pgc_encode_lut(uint8_t index, uint32_t rgb, uint8_t * out);

// IMAGEW: 8 pixels at x of the scan line y (from the top of the screen):
// set bits get the foreground, the others the background
uint8_t pgc_encode_pixels(uint16_t x, uint16_t y, uint8_t bits, uint8_t foreground, uint8_t background,
                          uint8_t * out);

// IMAGEW: count pixels (1 to PGC_RUN_LIMIT) of one color from x on the
// scan line y
#define PGC_RUN_LIMIT 128
uint8_t pgc_encode_run(uint16_t x, uint16_t y, uint16_t count, uint8_t color, uint8_t * out);

#endif
