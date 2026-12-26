/* PSP only: tells the compositor how to put the two buffers on the single screen. */
#ifndef DSFL_PSPSCREEN_H
#define DSFL_PSPSCREEN_H

enum { PSP_NORMAL = 0, PSP_SPLASH, PSP_SYRUM, PSP_CLASSIC, PSP_GUIDE };

void psp_mode(int mode);
void psp_splash_row(int x, int y, int w, int h);
void psp_layout(void); /* back to the chosen layout after the splash or Syrum */
void psp_intro(int frame, int focus); /* the start screen, drawn by psp/intro.c */
void psp_guide(int page); /* the full-screen guide; it takes the buttons until Circle closes it */
/* cells the arrows step through, in editor coordinates; cols 0 = none */
void psp_grid(int x, int y, int cw, int ch, int cols, int rows);
int psp_from_pad(void); /* the pointer was last moved with the arrows */
int psp_pointer(int *x, int *y); /* 1 when it shows over the editor, with its place there */

/* Things the arrows can jump to, in the coordinates of the buffer they are drawn in. */
typedef struct {
    short x, y, w, h;
    unsigned char scroll; /* PSP_SCROLL_*: pressing that way here scrolls the list instead */
} PspTarget;
#define PSP_TARGETS 200
enum {
    PSP_SCROLL_UP = 1,
    PSP_SCROLL_DOWN = 2,
    PSP_LINE = 4,
    PSP_SCROLL_LEFT = 8,
    PSP_SCROLL_RIGHT = 16
}; /* PSP_LINE: marked by a line, not a box */
unsigned long long psp_time_us(void); /* the clock: the start screen runs by it, not by frames drawn */
void psp_grid_more(int flags); /* PSP_SCROLL_UP / DOWN: the grid goes on past that edge */
void psp_target(int top, int x, int y, int w, int h, int scroll);
void psp_target_clear(int top);
void psp_modal(int on); /* a list is open: the arrows stay on the lower buffer, where it is */
void psp_target_cover(int top, int x, int y, int w, int h); /* something was drawn over them */
int psp_take_scroll(int *dx, int *dy); /* the arrows ran past the end of what shows */

#endif
