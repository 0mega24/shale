// SPDX-License-Identifier: BSD-2-Clause
/* Named cases for src/core: each row has a layout, the steps, and where everything is then. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/internal.h"
#include "core/model.h"

enum { MAX_WINDOWS = 32 };

struct world {
	struct shale_model model;
	shale_id windows[MAX_WINDOWS];
	char names[MAX_WINDOWS][8];
	int window_count;
};

struct test_case {
	const char *name, *layout, *steps, *expected;
};

/* Monitors of 1000x600 and 500x400, side by side. */
static const struct shale_display DISPLAYS[] = {
    {"laptop", "eDP-1", {-1000, 0, 1000, 600}, {-1000, 0, 1000, 600}, false},
    {"primary", "DP-1", {0, 0, 1000, 600}, {0, 0, 1000, 600}, true},
    {"secondary", "DP-2", {1000, 0, 1000, 600}, {1000, 0, 1000, 600}, true},
    {"reference", "DP-3", {2000, 0, 500, 400}, {2000, 0, 500, 400}, true},
    {"tv", "HDMI-1", {-2000, 0, 1000, 600}, {-2000, 0, 1000, 600}, true},
    {"narrow", "DP-4", {4000, 0, 800, 600}, {4000, 0, 800, 600}, true},
};

/* "desktop" and "laptop" are as the two real configs. The others are what a reload can bring. */
static const struct {
	const char *name, *lines;
} CONFIGS[] = {
    {"one", "1:primary 2:primary"},
    {"first", "1:primary"},
    {"second", "2:primary"},
    {"any", "1:any 2:any 3:any"},
    {"desktop", "1:primary 2:primary 3:primary "
		"4:primary 4.b:secondary,primary 4.c:reference,primary "
		"5:primary 5.b:secondary,primary 5.c:reference,primary "
		"6:secondary,primary 7:reference,primary 8:reference,primary 9:reference,primary "
		"0:primary 0.b:secondary,primary 0.c:reference,primary"},
    {"turned", "4.b:secondary,primary 4:primary"},
    {"no-4b", "1:primary 4:primary 4.c:reference,primary"},
    {"4-any", "4:primary 4.b:any"},
    {"4b-moves", "4:primary 4.b:reference"},
    {"laptop", "1:laptop 1.x:each,laptop 2:laptop 2.x:each,laptop 2.t:tv,laptop"},
    {"or-any", "1:primary,any 2:primary,any"},
    {"tv-line", "1:primary 2:primary 3:tv"},
    {"no-each", "1:laptop 2:laptop"},
    {"dock", "4:laptop 4.b:primary,laptop 4.c:secondary,primary,laptop"},
    {"only-each", "1:primary 1.x:each 2:primary"},
    {"three", "1:primary 2:primary 3:primary"},
    {"renamed", "1:primary 2=9:primary"},
    {"guest", "1:primary,secondary 2:secondary"},
    {"pair", "1:primary 4:primary 4.b:secondary,primary 6:secondary,primary"},
    {"wide", "4:primary 4.b:narrow,primary"},
    {"row3", "4:laptop 4.b:primary 4.c:secondary 8:primary"},
    {"other", "4:primary 4.b:secondary,reference,primary 4.c:reference,primary"},
    {"guest-any", "1:primary,secondary 2:any"},
    {"pair-any", "4:tv,any 4.b:secondary"},
    {"both-any", "4:tv,any 4.b:narrow,any"},
    {"guest-first", "1.b:secondary,primary 1.c:reference,primary"},
};

/* "*" is the focus and "~" a window below a fullscreen one, then window, box. A workspace follows
 * its monitor; "-" is a blank monitor. An empty cell is "+box" when it waits, "-box" when it stays.
 */
static const struct test_case CASES[] = {
    /* insert, remove, preselect */
    {"windows split the longer side", "one", "open a; open b; open c",
     "primary 1: a 0,0 500x600, b 500,0 500x300, *c 500,300 500x300"},
    {"a new window opens at the newest focused one", "one", "open a; open b; focus a; open c",
     "primary 1: a 0,0 500x300, b 500,0 500x600, *c 0,300 500x300"},
    {"a close gives the space back and focuses the newest", "one",
     "open a; open b; open c; focus a; focus c; close c",
     "primary 1: *a 0,0 500x600, b 500,0 500x600"},
    {"a preselection shows its space", "one", "open a; preselect a west 0.3",
     "primary 1: *a 300,0 700x600"},
    {"a new window takes the preselected space", "one", "open a; preselect a west 0.3; open b",
     "primary 1: a 300,0 700x600, *b 0,0 300x600"},
    {"a preselection to the south", "one", "open a; preselect a south 0.7; open b",
     "primary 1: a 0,0 1000x420, *b 0,420 1000x180"},
    {"a preselection without room still shows a pixel", "small",
     "open a; preselect a east 1; open b; preselect b east 1",
     "primary 1: a 0,0 120x200, *b 120,0 79x200"},
    {"a cancelled preselection has no effect", "one",
     "open a; preselect a west 0.3; preselect a cancel; open b",
     "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"a full subspace floats the next window", "small", "open a; open b; open c; open d; open e",
     "primary 1: a 0,0 100x100, b 100,0 100x100, c 100,100 100x100, d 0,100 100x100, "
     "*e 50,40 100x120"},

    {"without room each window keeps a pixel", "small",
     "open a; preselect a east 1; open b; preselect b east 1; open c; preselect c east 1; open d; "
     "preselect d east 1; open e",
     "primary 1: a 0,0 120x200, b 120,0 77x200, c 197,0 1x200, d 198,0 1x200, *e 199,0 1x200"},
    {"also in a part with more windows than the minimum", "one",
     "open x; preselect x west 0.006; open a; preselect a west 0.5; open b; preselect b south 0.5; "
     "open c; focus b; preselect b west 0.5; open d; preselect d west 0.5; open e; preselect e "
     "west "
     "0.5; open f; minimum 3x0 0x0",
     "primary 1: x 6,0 994x600, a 5,0 1x600, b 3,0 2x300, c 0,300 5x300, d 2,0 1x300, e 1,0 "
     "1x300, *f 0,0 1x300"},

    {"a subspace has its own minimum", "one", "minimum 600x0; open a; next-box floats; open b",
     "primary 1: a 0,0 1000x600, *b 250,120 500x360"},
    {"also as a share for each axis", "one", "minimum 0x0 0.5x0.6; open a; open b; next-box floats",
     "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"the box of the next window is known before it opens", "one",
     "next-box 0,0 1000x600; open a; next-box 500,0 500x600; open b; next-box 500,300 500x300; "
     "monocle; next-box 0,0 1000x600; tree; empty wait; next-box 500,300 500x300",
     "primary 1: a 0,0 500x600, *b 500,0 500x300, +500,300 500x300"},

    /* resize, flip, balance, equalize */
    {"a ratio is the share of that window", "one", "open a; open b; ratio b 0.3",
     "primary 1: a 0,0 700x600, *b 700,0 300x600"},
    {"in the split that shows", "one", "open a; open b; open c; float c; ratio b 0.3; tile c",
     "primary 1: a 0,0 700x600, b 700,0 300x300, *c 700,300 300x300"},
    {"or beside its preselected space", "one",
     "open a; refused ratio a 0.3; preselect a west 0.5; ratio a 0.3; refused ratio a 2",
     "primary 1: *a 700,0 300x600"},
    {"which has a share too", "one", "open a; preselect a west 0.5; ratio +a 0.3",
     "primary 1: *a 300,0 700x600"},
    {"no resize in monocle", "one", "open a; open b; monocle; refused resize a east 20; tree",
     "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"resize to the east", "one", "open a; open b; resize a east 20",
     "primary 1: a 0,0 520x600, *b 520,0 480x600"},
    {"resize moves the split that borders the side", "one",
     "open a; open b; open c; resize c west -100; resize c north 50",
     "primary 1: a 0,0 400x600, b 400,0 600x350, *c 400,350 600x250"},
    {"resize stops at the minimum and turns at once", "one",
     "open a; open b; resize a east 9000; resize a east -20",
     "primary 1: a 0,0 880x600, *b 880,0 120x600"},
    {"a side at the monitor edge does not move", "one", "open a; open b; refused resize a west 20",
     "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"on its way it meets the window beside it, not a nearer one that only touches its corner",
     "one", "open a; open b; focus a; open c; open d; focus b; open e; move-toward b west",
     "primary 1: a 0,0 250x300, b 250,0 250x300, c 0,300 250x300, d 250,300 250x300, *e 500,0 "
     "500x600"},
    {"flip at the vertical axis", "one", "open a; open b; resize a east -200; flip vertical",
     "primary 1: a 700,0 300x600, *b 0,0 700x600"},
    {"flip at the other axis changes nothing here", "one", "open a; open b; flip horizontal",
     "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"balance gives each window the same area", "one",
     "open a; open b; preselect b east 0.5; open c; preselect c east 0.5; open d; balance",
     "primary 1: a 0,0 250x600, b 250,0 250x600, c 500,0 250x600, *d 750,0 250x600"},
    {"equalize halves each split", "one", "open a; open b; resize a east 100; equalize",
     "primary 1: a 0,0 500x600, *b 500,0 500x600"},

    /* a split with more than two children */
    {"the others share the space of one that closes", "one",
     "open a; split a east 3; open b; open c; close b",
     "primary 1: a 0,0 500x600, *c 500,0 500x600"},
    {"in proportion", "one", "open a; split a east 3; open b; open c; ratio a 0.5; close c",
     "primary 1: a 0,0 667x600, *b 667,0 333x600"},
    {"a resize moves one boundary", "one",
     "open a; split a east 3; open b; open c; resize a east 100",
     "primary 1: a 0,0 433x600, b 433,0 234x600, *c 667,0 333x600"},
    {"on each side of the middle one", "one",
     "open a; split a east 3; open b; open c; resize b east 50; resize b west -100",
     "primary 1: a 0,0 233x600, b 233,0 484x600, *c 717,0 283x600"},
    {"up to the minimum of the next one", "one",
     "open a; split a east 3; open b; open c; resize a east 9000",
     "primary 1: a 0,0 567x600, b 567,0 100x600, *c 667,0 333x600"},
    {"also beside one with a share below the minimum", "one",
     "open a; split a east 3; open b; open c; ratio b 0.05; resize a east -100",
     "primary 1: a 0,0 375x600, b 375,0 200x600, *c 575,0 425x600"},
    {"and without a minimum: a pixel for each window", "one",
     "minimum 0x0 0x0; open a; split a east 3; open b; open c; resize b east 9000; resize b west "
     "-9000",
     "primary 1: a 0,0 1x600, b 1,0 998x600, *c 999,0 1x600"},
    {"the others keep their proportion around a ratio", "one",
     "open a; split a east 3; open b; open c; ratio a 0.2; ratio b 0.6",
     "primary 1: a 0,0 133x600, b 133,0 600x600, *c 733,0 267x600"},
    {"and have the minimum beside one with all", "one",
     "open a; split a east 3; open b; open c; ratio a 1",
     "primary 1: a 0,0 800x600, b 800,0 100x600, *c 900,0 100x600"},
    {"which can give it back", "one",
     "open a; split a east 3; open b; open c; ratio a 1; ratio a 0.5",
     "primary 1: a 0,0 500x600, b 500,0 250x600, *c 750,0 250x600"},
    {"the others keep their proportion below it", "one",
     "open a; split a east 3; open b; open c; ratio b 0.5; ratio a 1; ratio a 0.25",
     "primary 1: a 0,0 250x600, b 250,0 500x600, *c 750,0 250x600"},
    {"also when it closes", "one",
     "open a; split a east 3; open b; open c; ratio b 0.5; ratio a 1; close a",
     "primary 1: b 0,0 667x600, *c 667,0 333x600"},
    {"all get the same", "one", "open a; split a east 3; open b; open c; ratio a 0.6; equalize b",
     "primary 1: a 0,0 333x600, b 333,0 334x600, *c 667,0 333x600"},
    {"or as much as they have windows", "one",
     "open a; split a east 3; open b; open c; open d; ratio a 0.6; balance a",
     "primary 1: a 0,0 250x600, b 250,0 250x600, c 500,0 500x300, *d 500,300 500x300"},
    {"a flip turns all of them around", "one",
     "open a; split a east 3; open b; open c; ratio a 0.5; flip vertical",
     "primary 1: a 500,0 500x600, b 250,0 250x600, *c 0,0 250x600"},
    {"windows go round all of them", "one",
     "open a; split a east 3; open b; open c; ratio a 0.5; circulate forward",
     "primary 1: a 500,0 250x600, b 750,0 250x600, *c 0,0 500x600"},
    {"and back again", "one",
     "open a; split a east 3; open b; open c; ratio a 0.5; circulate backward",
     "primary 1: a 750,0 250x600, b 0,0 500x600, *c 500,0 250x600"},
    {"the middle one splits into two more of them", "one",
     "open a; split a east 3; open b; open c; split b east 2; open d",
     "primary 1: a 0,0 333x600, b 333,0 167x600, c 667,0 333x600, *d 500,0 167x600"},
    {"so all four are the same", "one",
     "open a; split a east 3; open b; open c; split b west 2; open d; equalize d",
     "primary 1: a 0,0 250x600, b 500,0 250x600, c 750,0 250x600, *d 250,0 250x600"},
    {"across it is a split of its own", "one",
     "open a; split a east 3; open b; open c; split b south 2; open d; ratio b 0.7; equalize "
     "c^",
     "primary 1: a 0,0 333x600, b 333,0 334x300, c 667,0 333x600, *d 333,300 334x300"},
    {"one of a pair makes it three", "one", "open a; open b; split b east 2; open c; equalize a",
     "primary 1: a 0,0 333x600, b 333,0 334x600, *c 667,0 333x600"},
    {"a new window splits one cell in two", "one",
     "open a; split a east 3; open b; open c; open d; equalize a",
     "primary 1: a 0,0 333x600, b 333,0 334x600, c 667,0 333x300, *d 667,300 333x300"},
    {"also in a preselected space", "one",
     "open a; split a east 3; open b; open c; preselect b east 0.4; choose b; open d; ratio a 0.5",
     "primary 1: a 0,0 500x600, b 500,0 100x600, c 750,0 250x600, *d 600,0 150x600"},
    {"that space goes, and the three stay", "one",
     "open a; split a east 3; open b; open c; preselect b south 0.3; preselect b cancel; "
     "ratio b 0.5",
     "primary 1: a 0,0 250x600, b 250,0 500x600, *c 750,0 250x600"},
    {"swap between two of these splits", "one",
     "open a; open b; split a south 3; split b south 3; open c; open d; open e; open f; swap "
     "c e",
     "primary 1: a 0,0 500x200, b 500,0 500x200, c 500,200 500x200, d 0,400 500x200, e 0,200 "
     "500x200, *f 500,400 500x200"},
    {"move from one into the other", "one",
     "open a; open b; split a south 3; split b south 3; open c; open d; open e; open f; "
     "next-to c e",
     "primary 1: a 0,0 500x300, b 500,0 500x200, c 750,200 250x200, d 0,300 500x300, e "
     "500,200 250x200, *f 500,400 500x200"},
    {"drop from one into the other", "one",
     "open a; open b; split a south 3; split b south 3; open c; open d; open e; open f; "
     "beside c e south",
     "primary 1: a 0,0 500x300, b 500,0 500x200, c 500,300 500x100, d 0,300 500x300, e "
     "500,200 500x100, *f 500,400 500x200"},
    {"a drop beside its own neighbour is no move", "one",
     "open a; split a east 3; open b; open c; refused beside c b east; refused beside a b "
     "west; refused beside b c west",
     "primary 1: a 0,0 333x600, b 333,0 334x600, *c 667,0 333x600"},
    {"but on the other side it is", "one",
     "open a; split a east 3; open b; open c; beside c a east",
     "primary 1: a 0,0 250x600, b 500,0 500x600, *c 250,0 250x600"},
    {"the space of one that floats is shared", "one",
     "open a; split a east 3; open b; open c; float b",
     "primary 1: a 0,0 500x600, b 250,120 500x360, *c 500,0 500x600"},
    {"and there again when it comes back", "one",
     "open a; split a east 3; open b; open c; float b; ratio a 0.7; tile b",
     "primary 1: a 0,0 467x600, b 467,0 333x600, *c 800,0 200x600"},
    {"also after a resize across it", "one",
     "open a; split a east 3; open b; open c; float b; resize a east 100; tile b",
     "primary 1: a 0,0 400x600, b 400,0 333x600, *c 733,0 267x600"},
    {"three come back from an unplug", "desktop",
     "show 4; open a 4/secondary; split a east 3; open b 4/secondary; "
     "open c 4/secondary; ratio b 0.5; unplug "
     "secondary; plug secondary; resize b east 50",
     "primary 4; secondary 4: a 1000,0 250x600, b 1250,0 550x600, c 1800,0 200x600; "
     "reference 4"},
    {"and close there on the other monitor", "desktop",
     "show 4; open a 4/secondary; split a east 3; open b 4/secondary; "
     "open c 4/secondary; ratio b 0.5; unplug "
     "secondary; close a; plug secondary",
     "primary 4; secondary 4: b 1000,0 667x600, c 1667,0 333x600; reference 4"},

    /* swap, circulate, move, direction */
    {"swap", "one", "open a; open b; open c; swap a c",
     "primary 1: a 500,300 500x300, b 500,0 500x300, *c 0,0 500x600"},
    {"swap with a window on another monitor", "desktop",
     "show 4; open a; open b 4/secondary; swap a b",
     "primary 4: b 0,0 1000x600; secondary 4: *a 1000,0 1000x600; reference 4"},
    {"swap two subspaces", "desktop",
     "show 4; open a; open b 4/secondary; swap-subspaces 4/primary 4/secondary",
     "primary 4: b 0,0 1000x600; secondary 4: *a 1000,0 1000x600; reference 4"},
    {"windows go round one cell", "one", "open a; open b; open c; circulate forward",
     "primary 1: a 500,0 500x300, b 500,300 500x300, *c 0,0 500x600"},
    {"one window stays, and its preselection ends", "one",
     "open a; preselect a east 0.3; refused circulate forward", "primary 1: *a 0,0 1000x600"},
    {"and back", "one", "open a; open b; open c; circulate backward",
     "primary 1: a 500,300 500x300, b 0,0 500x600, *c 500,0 500x300"},
    {"next to a window, on its longer side", "one", "open a; open b; next-to a b",
     "primary 1: a 500,0 500x600, *b 0,0 500x600"},
    {"or in its preselected space", "one",
     "open a; open b; open c; preselect a north 0.5; next-to c a",
     "primary 1: a 0,300 500x300, b 500,0 500x600, *c 0,0 500x300"},
    {"not next to itself", "one", "open a; open b; refused next-to a a",
     "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"half a pixel goes to the first side", "one", "open a; open b; ratio a 0.1875",
     "primary 1: a 0,0 188x600, *b 188,0 812x600"},
    {"move beside", "one", "open a; open b; beside a b south",
     "primary 1: a 0,300 1000x300, *b 0,0 1000x300"},
    {"balance leaves the split of a window that floats", "one",
     "open a; open b; open c; ratio c 0.3; float c; balance; tile c",
     "primary 1: a 0,0 500x600, b 500,0 500x420, *c 500,420 500x180"},
    {"beside a preselection the same side counts as another place", "one",
     "open a; open b; preselect b south 0.5; beside a b west",
     "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"without it that is no move", "one", "open a; open b; refused beside a b west",
     "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"it needs room for both", "small", "open a; open b; refused beside b a west; beside b a north",
     "primary 1: a 0,100 200x100, *b 0,0 200x100"},
    {"monocle has no sides", "one", "open a; open b; monocle; refused beside b a south; tree",
     "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"a window of a hidden workspace moves among its own", "one",
     "open a; open b; show 2; open c; move-toward b west; show 1",
     "primary 1: a 500,0 500x600, *b 0,0 500x600; hidden c"},
    {"move takes the facing edge", "one", "open a; open b; open c; move-toward c west",
     "primary 1: a 0,0 250x600, b 500,0 500x600, *c 250,0 250x600"},
    {"move swaps when that order holds", "one", "open a; open b; move-toward b west",
     "primary 1: a 500,0 500x600, *b 0,0 500x600"},
    {"move at the edge joins the next monitor", "desktop",
     "show 4; open a; open b; move-toward b east",
     "primary 4: a 0,0 1000x600; secondary 4: *b 1000,0 1000x600; reference 4"},
    {"move at the edge splits the window there", "desktop",
     "show 4; open a; open b 4/secondary; move-toward a east",
     "primary 4; secondary 4: *a 1000,0 500x600, b 1500,0 500x600; reference 4"},
    {"or when the edge has no room for two", "small", "open a; open b; open c; move-toward a east",
     "primary 1: a 100,0 100x100, b 0,0 100x200, *c 100,100 100x100"},
    {"side by side with another subspace, the window there is the next one", "desktop",
     "show 4; open a; open b; open c 4/secondary; unplug secondary; move-toward b east",
     "primary 4: a 0,0 500x600, *b 500,0 250x600, c 750,0 250x600; reference 4"},
    {"move at the last edge", "one", "open a; refused move-toward a east",
     "primary 1: *a 0,0 1000x600"},

    /* parts: what the user sees of the tree. "+a" is the space that a preselects */
    {"the space is on its side of the window", "one",
     "open a; open b; parts a|b; preselect b west 0.3; parts a|+b|b; preselect b east 0.3; "
     "parts a|b|+b",
     "primary 1: a 0,0 500x600, *b 500,0 150x600"},
    {"an empty cell and its space are two parts", "one",
     "open a; empty stay; preselect e1 north 0.5; parts a|+e|e",
     "primary 1: *a 0,0 500x600, -500,0 500x600"},
    {"a window that floats or is fullscreen is not in the tree", "one",
     "open a; open b; open c; float b; parts a|c; fullscreen a; parts c",
     "primary 1: *a 0,0 1000x600, ~b 250,120 500x360, ~c 500,0 500x600"},
    {"a hidden one is", "one", "open a; open b; conceal a; parts a|b",
     "primary 1: *b 500,0 500x600; hidden a"},
    {"the user can choose a space", "one",
     "open a; preselect a west 0.3; chosen a; choose +a; chosen +a; choose a; chosen a",
     "primary 1: *a 300,0 700x600"},
    {"until the window gets the focus", "one",
     "open a; preselect a west 0.3; choose +a; focus a; chosen a", "primary 1: *a 300,0 700x600"},
    {"or the preselection ends", "one",
     "open a; preselect a west 0.3; choose +a; preselect a cancel; chosen a; refused choose +a",
     "primary 1: *a 0,0 1000x600"},
    {"an empty cell in a chosen space is chosen", "one",
     "open a; preselect a west 0.3; choose +a; empty stay; chosen e",
     "primary 1: *a 300,0 700x600, -0,0 300x600"},
    {"a window takes the space of another one", "one",
     "open a; open b; preselect a west 0.5; swap b +a",
     "primary 1: a 500,0 500x600, *b 0,0 500x600"},
    {"in the space of its own the preselection ends", "one",
     "open a; preselect a west 0.5; swap +a a; parts a", "primary 1: *a 0,0 1000x600"},
    {"a space splits as a cell of its own", "one",
     "open a; preselect a west 0.5; split +a west 2; parts e|e|a",
     "primary 1: *a 500,0 500x600, +0,0 250x600, -250,0 250x600"},
    {"a hidden window of another workspace takes a space, and stays hidden", "one",
     "open a; open b 2/primary; conceal b; preselect a west 0.25; swap b +a; parts b|a",
     "primary 1: *a 250,0 750x600; hidden b"},
    {"the preselection of a window ends when it moves away", "desktop",
     "show 4; open a; preselect a east 0.5; send a 4/secondary; parts a",
     "primary 4; secondary 4: *a 1000,0 1000x600; reference 4"},
    {"a flip of a window turns the split that it is in", "one",
     "open a; open b; open c; flip-at c horizontal",
     "primary 1: a 0,0 500x600, b 500,300 500x300, *c 500,0 500x300"},
    {"a flip of the split above that one", "one", "open a; open b; open c; flip-at c^^ vertical",
     "primary 1: a 500,0 500x600, b 0,0 500x300, *c 0,300 500x300"},
    {"a split has a share, but not the one at the top", "one",
     "open a; open b; open c; ratio c 0.4; ratio c^ 0.3; refused ratio c^^ 0.3",
     "primary 1: a 0,0 700x600, b 700,0 300x360, *c 700,360 300x240"},
    {"balance and equalize from a window change the split above it", "one",
     "open a; open b; open c; ratio a 0.9; ratio c 0.9; equalize c; balance a",
     "primary 1: a 0,0 333x600, b 333,0 667x300, *c 333,300 667x300"},
    {"a preselected space is in a split with its window", "one",
     "open a; open b; preselect b south 0.3; ratio b 0.6; ratio b^ 0.2; open c",
     "primary 1: a 0,0 800x600, b 800,0 200x360, *c 800,360 200x240"},
    {"a window that floats is in no split", "one",
     "open a; open b; float a; refused equalize a; tile a",
     "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"or its own space", "one", "open a; preselect a north 0.3; flip-at a horizontal; parts a|+a",
     "primary 1: *a 0,0 1000x420"},

    /* workspaces */
    {"a hidden workspace keeps its windows and focus", "one",
     "open a; open b; focus a; show 2; open c; show 1",
     "primary 1: *a 0,0 500x600, b 500,0 500x600; hidden c"},
    {"focus of a hidden window shows its workspace", "one", "open a; show 2; focus a",
     "primary 1: *a 0,0 1000x600"},
    {"a moved window leaves the focus to the rest", "one", "open a; open b; send b 2",
     "primary 1: *a 0,0 1000x600; hidden b"},
    {"and has it where it went", "one", "open a; open b; send b 2; show 2",
     "primary 2: *b 0,0 1000x600; hidden a"},
    {"a window closes on a hidden workspace: the one before it has the focus there", "one",
     "open a; open b; open c; show 2; close c; show 1",
     "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"a floating window that had the focus has it again", "one",
     "open f - float; open a; focus f; show 2; show 1",
     "primary 1: *f 250,120 500x360, a 0,0 1000x600"},
    {"when it closes, the focus goes to the one before it, not to another floating one", "one",
     "open f - float; open g - float; open a; focus f; close f",
     "primary 1: g 250,120 500x360, *a 0,0 1000x600"},
    {"a window opened elsewhere does not take the focus", "one", "open a; open b 2/primary",
     "primary 1: *a 0,0 1000x600; hidden b"},
    {"a workspace shows on each of its monitors", "desktop", "show 4; show 6",
     "primary 4; secondary 6; reference 4"},

    /* floating */
    {"a floating window gets a default box and its cell closes", "one", "open a; open b; float b",
     "primary 1: a 0,0 1000x600, *b 250,120 500x360"},
    {"a tiled again window returns to its place", "one", "open a; open b; open c; float b; tile b",
     "primary 1: a 0,0 500x600, b 500,0 500x300, *c 500,300 500x300"},
    {"a floating box is scaled to a smaller monitor", "desktop",
     "show 4; open a; float a; box a 500,300 400x200; send a 4/reference",
     "primary 4; secondary 4; reference 4: *a 2100,166 400x200"},
    {"one in the middle stays there", "any",
     "open a - float; box a 350,200 300x200; plug reference; unplug primary",
     "reference 1: *a 2100,100 300x200"},
    {"also the box that it has after fullscreen", "desktop",
     "show 4; open a; float a; box a 700,400 300x200; fullscreen a; send a 4/reference; fullscreen "
     "a off",
     "primary 4; secondary 4; reference 4: *a 2200,200 300x200"},
    {"a floating box can lie partly outside", "one", "open a; float a; box a 700,450 400x200",
     "primary 1: *a 700,450 400x200"},
    {"and its centre can be on no monitor", "one", "open a; float a; box a 100,-900 400x1000",
     "primary 1: *a 100,-900 400x1000"},
    {"one that is larger than its monitor stays where it is", "one",
     "open a; float a; box a 0,0 5000x5000; unplug primary; plug primary; fullscreen a; fullscreen "
     "a off",
     "primary 1: *a 0,0 5000x5000"},
    {"one that is outside comes back with its centre", "one",
     "open a; float a; box a 3000,-900 400x200", "primary 1: *a 799,-100 400x200"},

    {"a snapped one fills half of the area", "panel", "open a; float a; snap a west",
     "primary 1: *a 0,30 500x570"},
    {"or the lower half", "panel", "open a; float a; snap a south", "primary 1: *a 0,315 1000x285"},
    {"its own box comes back", "panel",
     "open a; float a; box a 100,100 300x200; snap a east; snap a off",
     "primary 1: *a 100,100 300x200"},
    {"a new box ends it", "one",
     "open a; float a; box a 100,100 300x200; snap a east; box a 200,100 300x200",
     "primary 1: *a 200,100 300x200"},
    {"so does a size that its client chooses", "one",
     "open a; float a; box a 100,100 300x200; snap a east; size a 100x100",
     "primary 1: *a 200,150 100x100"},
    {"another state ends it", "one",
     "open a; float a; box a 100,100 300x200; snap a east; tile a; float a",
     "primary 1: *a 100,100 300x200"},
    {"the state that it has too", "one",
     "open a; float a; box a 100,100 300x200; snap a east; float a",
     "primary 1: *a 100,100 300x200"},
    {"and maximize", "one",
     "open a; float a; box a 100,100 300x200; snap a east; maximize a; maximize a off",
     "primary 1: *a 100,100 300x200"},
    {"fullscreen lies over it", "one",
     "open a; float a; snap a north; fullscreen a; fullscreen a off", "primary 1: *a 0,0 1000x300"},
    {"it goes along to another monitor", "desktop",
     "show 4; open a; float a; snap a west; send a 4/reference",
     "primary 4; secondary 4; reference 4: *a 2000,0 250x400"},
    {"an unplug and back leave it there", "desktop",
     "show 4; open a 4/secondary; float a; snap a west; unplug secondary; plug secondary",
     "primary 4; secondary 4: a 1000,0 500x600; reference 4"},

    {"a window can open floating", "one", "open a; preselect a west 0.3; open b - float; open c",
     "primary 1: a 300,0 700x600, b 250,120 500x360, *c 0,0 300x600"},

    /* dialogs */
    {"it is above its fullscreen parent, with the focus", "one",
     "open a; fullscreen a; open d - float of-a", "primary 1: a 0,0 1000x600, *d 250,120 500x360"},
    {"also the dialog of a dialog", "one",
     "open a; fullscreen a; open d - float of-a; open e - float of-d",
     "primary 1: a 0,0 1000x600, d 250,120 500x360, *e 250,120 500x360"},
    {"another window is below", "one", "open a; open b; fullscreen a; open d - float of-b",
     "primary 1: *a 0,0 1000x600, ~b 500,0 500x600, ~d 250,120 500x360"},
    {"it still has the focus after a look at another workspace", "one",
     "open a; fullscreen a; open d - float of-a; show 2; show 1",
     "primary 1: a 0,0 1000x600, *d 250,120 500x360"},
    {"when it closes, its parent has the focus", "one",
     "open a; open b; open d - float of-a; focus b; focus d; close d",
     "primary 1: *a 0,0 500x600, b 500,0 500x600"},
    {"but not when the parent is on a hidden workspace", "one",
     "open a; show 2; open b; open d - float of-a; close d",
     "primary 2: *b 0,0 1000x600; hidden a"},
    {"it opens where its visible parent is", "desktop",
     "show 4; open a; monitor secondary; open d - float of-a",
     "primary 4: a 0,0 1000x600, d 250,120 500x360; secondary 4; reference 4"},
    {"and where the user is when the parent is hidden", "one",
     "open a; show 2; open d - float of-a", "primary 2: *d 250,120 500x360; hidden a"},
    {"a parent that comes later", "one", "open a; open d - float; fullscreen a; parent d a",
     "primary 1: *a 0,0 1000x600, d 250,120 500x360"},
    {"no window is a dialog of its own dialog", "one",
     "open a; open d - float of-a; refused parent a d; refused parent a a",
     "primary 1: a 0,0 1000x600, *d 250,120 500x360"},
    {"without the parent in the middle, its dialogs belong to the first one", "one",
     "open a; open d - float of-a; open e - float of-d; close d; fullscreen a",
     "primary 1: a 0,0 1000x600, *e 250,120 500x360"},
    {"unplug and replug", "desktop",
     "show 4; open a 4/secondary; focus a; fullscreen a; open d - float of-a; "
     "box d 1400,250 200x100; unplug secondary; plug secondary",
     "primary 4; secondary 4: a 1000,0 1000x600, *d 1400,250 200x100; reference 4"},

    /* hidden windows, and windows that leave the focus */
    {"a hidden window keeps its cell", "one", "open a; open b; conceal b",
     "primary 1: *a 0,0 500x600; hidden b"},
    {"and shows when the user focuses it", "one", "open a; open b; conceal b; focus b",
     "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"or when it is not hidden any more", "one", "open a; open b; conceal b; conceal b off",
     "primary 1: *a 0,0 500x600, b 500,0 500x600"},
    {"a hidden fullscreen window covers nothing", "one", "open a; open b; fullscreen b; conceal b",
     "primary 1: *a 0,0 500x600; hidden b"},
    {"monocle shows the next one", "one", "open a; open b; monocle; conceal b",
     "primary 1: *a 0,0 1000x600; hidden b"},
    {"a sticky one is hidden too", "one", "open a; open b; sticky b; conceal b; show 2",
     "primary 2; hidden a b"},
    {"a window can open hidden", "one", "open a; open b - tile hidden",
     "primary 1: *a 0,0 500x600; hidden b"},
    {"unplug and replug keep it hidden", "desktop",
     "show 4; open a; open b 4/secondary; conceal b; unplug secondary; plug secondary",
     "primary 4: *a 0,0 1000x600; secondary 4; reference 4; hidden b"},
    {"and a move to another monitor", "desktop",
     "show 4; open a; open b; conceal b; send b 4/secondary",
     "primary 4: *a 0,0 1000x600; secondary 4; reference 4; hidden b"},
    {"a window can leave the focus where it is", "one", "open a; open b - tile behind",
     "primary 1: *a 0,0 500x600, b 500,0 500x600"},
    {"a pseudo-tiled window keeps its size in its cell", "one",
     "open a; float a; box a 0,0 300x2000; open b; pseudo a",
     "primary 1: a 100,0 300x600, *b 500,0 500x600"},

    /* empty cells */
    {"a waiting cell takes the next window", "one", "open a; empty wait; open b",
     "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"a cell that stays empty does not", "one", "open a; empty stay; open b",
     "primary 1: a 0,0 500x300, *b 0,300 500x300, -500,0 500x600"},
    {"but alone it does", "one", "empty stay; open a", "primary 1: *a 0,0 1000x600"},
    {"also beside the cells of floating windows", "one",
     "open a; float a; empty stay; open b; tile a", "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"a window opens beside the empty cell that the user chose", "one",
     "open a; empty stay; refused choose e2; choose e1; open b",
     "primary 1: a 0,0 500x600, *b 500,300 500x300, -500,0 500x300"},
    {"when no window had the focus, the neighbour of a closed one is next", "one",
     "empty stay; empty stay; open a; close a; open b",
     "primary 1: *b 0,300 500x300, -0,0 500x300, -500,0 500x600"},
    {"of windows that never had the focus, the last one has it", "one",
     "open a 2/primary tile behind; open b 2/primary tile behind; open c 2/primary tile behind; "
     "show 2",
     "primary 2: a 0,0 500x600, b 500,0 500x300, *c 500,300 500x300"},
    {"and the neighbour of a closed one is next", "one",
     "open a 2/primary tile behind; open b 2/primary tile behind; open c 2/primary tile behind; "
     "show 2; focus c; close c",
     "primary 2: a 0,0 500x600, *b 500,0 500x600"},
    {"the next one goes beside a window that opened without the focus", "one",
     "open a; open b - tile behind; open c",
     "primary 1: a 0,0 500x600, b 500,0 500x300, *c 500,300 500x300"},
    {"an empty cell can be resized", "one", "open a; empty stay; resize e1 west -100",
     "primary 1: *a 0,0 400x600, -400,0 600x600"},
    {"a waiting one alone gives all its space", "one", "empty wait; open a",
     "primary 1: *a 0,0 1000x600"},
    {"a split makes equal waiting cells", "one", "open a; split a east 2",
     "primary 1: *a 0,0 500x600, +500,0 500x600"},
    {"windows take them in tree order", "one", "open a; split a west 3; open b",
     "primary 1: a 667,0 333x600, *b 0,0 333x600, +333,0 334x600"},
    {"also when one of them is split again", "one",
     "open a; split a east 2; split e1 south 3; open b; open c; open d",
     "primary 1: a 0,0 500x600, b 500,0 500x200, c 500,200 500x200, *d 500,400 500x200"},
    {"no split below the minimum", "small", "open a; refused split a east 3",
     "primary 1: *a 0,0 200x200"},
    {"a preselection comes first", "one",
     "open a; empty wait; preselect a west 0.3; choose a; open b",
     "primary 1: a 150,0 350x600, *b 0,0 150x600, +500,0 500x600"},
    {"an empty cell takes the preselected space", "one", "open a; preselect a west 0.3; empty stay",
     "primary 1: *a 300,0 700x600, -0,0 300x600"},
    {"a close keeps the empty cell", "one", "open a; open b; empty stay; close b",
     "primary 1: *a 0,0 500x600, -500,0 500x600"},
    {"a moved window leaves the waiting one", "one",
     "open a; empty wait; choose a; open b 2/primary; send b 1",
     "primary 1: *a 0,0 500x300, b 0,300 500x300, +500,0 500x600"},
    {"and goes beside it when it came last", "one",
     "open a; empty wait; open b 2/primary; send b 1",
     "primary 1: *a 0,0 500x600, b 500,300 500x300, +500,0 500x300"},
    {"it can start to wait", "one", "open a; empty stay; wait e1; open b",
     "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"a swap leaves it behind", "one", "open a; open b; empty stay a; swap b e1",
     "primary 1: a 0,0 500x300, *b 0,300 500x300, -500,0 500x600"},
    {"windows go round through it", "one", "open a; empty stay; open b; circulate forward",
     "primary 1: a 0,300 500x300, *b 500,0 500x600, -0,0 500x300"},

    /* the next window goes to the one with the focus, also when that one has another cell */
    {"after a swap", "one", "open a; open b; open c; swap a c; open d",
     "primary 1: a 500,300 500x300, b 500,0 500x300, c 0,0 500x300, *d 0,300 500x300"},
    {"after a swap with a window of another workspace", "desktop",
     "show 4; open b 4/secondary; open c 4/secondary; open a; swap a b; open d",
     "primary 4: b 0,0 1000x600; secondary 4: c 1500,0 500x600, a 1000,0 500x300, *d 1000,300 "
     "500x300; reference 4"},
    {"after a round", "one", "open a; open b; open c; focus a; circulate forward; open d",
     "primary 1: a 500,0 250x300, b 500,300 500x300, c 0,0 500x600, *d 750,0 250x300"},
    {"a chosen space stays where it is", "one",
     "open a; open b; preselect a west 0.3; choose +a; swap a b; chosen +b",
     "primary 1: a 500,0 500x600, *b 150,0 350x600"},
    {"a space of a swapped workspace is still chosen", "desktop",
     "show 4; open a; open b 4/secondary; preselect a west 0.3; choose +a; "
     "swap-subspaces 4/primary 4/secondary; go 4/secondary; chosen +a",
     "primary 4: b 0,0 1000x600; secondary 4: *a 1300,0 700x600; reference 4"},
    {"a new space is not chosen because an old one was", "one",
     "open a; preselect a west 0.3; choose +a; preselect a cancel; preselect a east 0.5; "
     "chosen a",
     "primary 1: *a 0,0 500x600"},
    {"a space that is too small for a split stays a space", "one",
     "open a; preselect a west 0.3; refused split +a south 90; parts +a|a",
     "primary 1: *a 300,0 700x600"},
    {"a chosen space of a workspace that a reload ends is still chosen", "one",
     "reload three; show 3; open a; preselect a west 0.3; choose +a; reload one; chosen +a",
     "primary 2: *a 300,0 700x600"},
    {"it needs room", "small", "open a; empty stay; empty stay; refused empty stay",
     "primary 1: *a 0,0 100x100, -0,100 100x100, -100,0 100x200"},
    {"but not in a preselected space", "small",
     "open a; empty stay; empty stay; preselect a east 0.5; empty stay",
     "primary 1: *a 0,0 50x100, -50,0 50x100, -0,100 100x100, -100,0 100x200"},
    {"a flip takes it along", "one", "open a; empty stay; flip vertical",
     "primary 1: *a 500,0 500x600, -0,0 500x600"},
    {"balance counts it", "one", "open a; empty stay; resize a east 200; balance",
     "primary 1: *a 0,0 500x600, -500,0 500x600"},
    {"a window goes beside it, on its longer side", "one",
     "open a; empty stay; open b; next-to b e1",
     "primary 1: a 0,0 500x600, *b 500,300 500x300, -500,0 500x300"},
    {"or in the space that it preselects", "one",
     "open a; empty stay; open b; preselect e1 south 0.3; next-to b e1",
     "primary 1: a 0,0 500x600, *b 500,180 500x420, -500,0 500x180"},
    {"the next window goes to the focused window all the same", "one",
     "open a; empty stay; preselect e1 south 0.3; open b",
     "primary 1: a 0,0 500x300, *b 0,300 500x300, -500,0 500x600"},
    {"but alone, its preselection counts", "one", "empty stay; preselect e1 west 0.3; open a",
     "primary 1: *a 0,0 300x600, -300,0 700x600"},
    {"also before a waiting one is filled", "one",
     "empty wait; preselect e1 west 0.3; open a; open b",
     "primary 1: a 0,0 300x600, *b 300,0 700x600"},
    {"a cancelled one is gone", "one",
     "empty stay; refused preselect e1 cancel; preselect e1 west 0.3; preselect e1 cancel; open a",
     "primary 1: *a 0,0 1000x600"},
    {"a flip turns its preselection", "one",
     "empty stay; preselect e1 west 0.3; flip vertical; open a",
     "primary 1: *a 700,0 300x600, -0,0 700x600"},
    {"beside it needs room too", "small",
     "open a; empty stay; empty stay; refused next-to a e1; next-to a e2",
     "primary 1: *a 100,100 100x100, -0,0 100x200, -100,0 100x100"},
    {"a subspace with only empty cells takes no space as a guest", "desktop",
     "show 4; open a; monitor secondary; empty stay; unplug secondary",
     "primary 4: *a 0,0 1000x600; reference 4"},
    {"and has them again after the return", "desktop",
     "show 4; open a; monitor secondary; empty stay; unplug secondary; plug secondary",
     "primary 4: a 0,0 1000x600; secondary 4: -1000,0 1000x600; reference 4"},

    /* fullscreen */
    {"fullscreen covers the panel and takes the focus", "panel", "open a; open b; fullscreen a",
     "primary 1: *a 0,0 1000x600, ~b 500,30 500x570"},
    {"it returns to its cell", "panel", "open a; open b; fullscreen b; fullscreen b off",
     "primary 1: a 0,30 500x570, *b 500,30 500x570"},
    {"it returns to its floating box", "one",
     "open a; float a; box a 100,100 300x200; fullscreen a; fullscreen a off",
     "primary 1: *a 100,100 300x200"},
    {"also to one that it got meanwhile", "one",
     "open a; float a; fullscreen a; box a 100,100 300x200; fullscreen a off",
     "primary 1: *a 100,100 300x200"},
    {"another mode ends it", "one", "open a; fullscreen a; float a",
     "primary 1: *a 250,120 500x360"},
    {"it covers the monitor that a swap brings it to", "desktop",
     "show 4; open a; open b 4/reference; fullscreen a; swap-subspaces 4/primary 4/reference",
     "primary 4: b 0,0 1000x600; secondary 4; reference 4: *a 2000,0 500x400"},
    {"a window that opens below it waits", "one", "open a; fullscreen a; open b",
     "primary 1: *a 0,0 1000x600, ~b 500,0 500x600"},
    {"the user can focus a window below it", "one", "open a; open b; fullscreen b; focus a",
     "primary 1: ~*a 0,0 500x600, b 0,0 1000x600"},
    {"it stays on its workspace", "one", "open a; fullscreen a; show 2; open b",
     "primary 2: *b 0,0 1000x600; hidden a"},
    {"the newest of two is in front", "one", "open a; open b; fullscreen a; fullscreen b; focus a",
     "primary 1: *a 0,0 1000x600, ~b 0,0 1000x600"},
    {"a focus that an unplug puts below it goes to it", "desktop",
     "show 4; open a; open b 4/secondary; fullscreen a; focus b; unplug secondary",
     "primary 4: *a 0,0 1000x600, ~b 500,0 500x600; reference 4"},
    {"and comes back", "desktop",
     "show 4; open a; open b 4/secondary; fullscreen a; focus b; unplug secondary; plug secondary",
     "primary 4: a 0,0 1000x600; secondary 4: *b 1000,0 1000x600; reference 4"},

    /* maximized */
    {"maximized it fills the area, and the other tiles wait", "panel", "open a; open b; maximize a",
     "primary 1: *a 0,30 1000x570; hidden b"},
    {"its end changes no place", "panel", "open a; open b; open c; maximize a; maximize a off",
     "primary 1: *a 0,30 500x570, b 500,30 500x285, c 500,315 500x285"},
    {"a focus on another tile ends it", "one", "open a; open b; maximize a; focus b; focus a",
     "primary 1: *a 0,0 500x600, b 500,0 500x600"},
    {"so does a tile that opens", "one", "open a; maximize a; open b; focus a",
     "primary 1: *a 0,0 500x600, b 500,0 500x600"},
    {"one that opens without the focus waits", "one", "open a; maximize a; open b - tile behind",
     "primary 1: *a 0,0 1000x600; hidden b"},
    {"a floating one is above it", "one",
     "open a; open b; maximize a; open d - float; focus a; focus d",
     "primary 1: a 0,0 1000x600, *d 250,120 500x360; hidden b"},
    {"until it becomes a tile", "one", "open a; maximize a; open d - float; tile d; focus a",
     "primary 1: *a 0,0 500x600, d 500,0 500x600"},
    {"of two the newer one stays", "one", "open a; open b; maximize a; maximize b; maximize b off",
     "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"another mode ends it", "one", "open a; open b; maximize a; float a; tile a",
     "primary 1: *a 0,0 500x600, b 500,0 500x600"},
    {"fullscreen is above it", "panel",
     "open a; open b; maximize a; fullscreen a; fullscreen a off",
     "primary 1: *a 0,30 1000x570; hidden b"},
    {"the focus on a tile below fullscreen ends it", "one",
     "open a; open b; maximize a; fullscreen a; focus b; fullscreen a off",
     "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"also when the focus goes back", "one",
     "open a; open b; maximize a; fullscreen a; focus b; focus a; fullscreen a off",
     "primary 1: *a 0,0 500x600, b 500,0 500x600"},
    {"a hidden one hides nothing", "one", "open a; open b; maximize a; conceal a",
     "primary 1: *b 500,0 500x600; hidden a"},
    {"and is maximized when it comes again", "one",
     "open a; open b; maximize a; conceal a; focus b; focus a",
     "primary 1: *a 0,0 1000x600; hidden b"},
    {"a close shows the others", "one", "open a; open b; maximize a; close a",
     "primary 1: *b 0,0 1000x600"},
    {"a floating one keeps its box and hides nothing", "panel",
     "open a; open b; float b; box b 100,100 300x200; maximize b; focus a",
     "primary 1: *a 0,30 1000x570, b 0,30 1000x570"},
    {"which it has again", "panel",
     "open a; open b; float b; box b 100,100 300x200; maximize b; maximize b off",
     "primary 1: a 0,30 1000x570, *b 100,100 300x200"},
    {"another monitor does not end it", "desktop",
     "show 4; open a; open b; open c 4/secondary; maximize a; focus c",
     "primary 4: a 0,0 1000x600; secondary 4: *c 1000,0 1000x600; reference 4; hidden b"},
    {"nor does another workspace", "one", "open a; open b; maximize a; show 2; open c; show 1",
     "primary 1: *a 0,0 1000x600; hidden b c"},
    {"an unplug and back change nothing", "desktop",
     "show 4; open a 4/secondary; open b 4/secondary; focus b; maximize a; unplug secondary; plug "
     "secondary",
     "primary 4; secondary 4: *a 1000,0 1000x600; reference 4; hidden b"},
    {"it goes along to another subspace", "desktop",
     "show 4; open a; open b 4/secondary; maximize a; send a 4/secondary",
     "primary 4; secondary 4: *a 1000,0 1000x600; reference 4; hidden b"},
    {"where a tile that comes later ends it", "one",
     "open a; maximize a; show 2; open b; send b 1; show 1",
     "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"in a row the view stays", "one",
     "columns; open a; open b; open c; focus b; maximize b; maximize b off",
     "primary 1: *b 0,0 500x600, c 500,0 500x600; hidden a"},
    {"it fills the area there too", "one", "columns; open a; open b; open c; focus b; maximize b",
     "primary 1: *b 0,0 1000x600; hidden a c"},
    {"on a canvas its place stays taken", "one",
     "canvas; open a; open b; maximize b; open c - tile behind; maximize b off",
     "primary 1: a 0,0 500x600, *b 500,0 500x600; hidden c"},
    {"and the view does not move", "one", "canvas; open a; open b; maximize b; refused view 100 0",
     "primary 1: *b 0,0 1000x600; hidden a"},
    {"a row over two monitors shows its part on the other one", "pair",
     "show 4; span; open a; open b; open c; open d; focus a; maximize a",
     "primary 4: *a 0,0 1000x600; secondary 4: c 1000,0 500x600, d 1500,0 500x600; hidden b"},
    {"where a focus does not end it", "pair",
     "show 4; span; open a; open b; open c; open d; maximize a; focus d",
     "primary 4: a 0,0 1000x600; secondary 4: c 1000,0 500x600, *d 1500,0 500x600; hidden b"},
    {"each monitor can have one", "pair",
     "show 4; span; open a; open b; open c; open d; maximize a; maximize d",
     "primary 4: a 0,0 1000x600; secondary 4: *d 1000,0 1000x600; hidden b c"},
    {"also after an unplug and back", "pair",
     "show 4; span; open a; open b; open c; open d; maximize a; maximize d; unplug secondary; "
     "plug secondary",
     "primary 4: a 0,0 1000x600; secondary 4: *d 1000,0 1000x600; hidden b c"},
    {"a hidden one that the user focuses shows, also when another workspace is on its monitor",
     "pair", "show 4; span; open a; open b; maximize b; conceal b; maximize a; show 1; focus b",
     "primary 4: *b 0,0 1000x600; secondary 4; hidden a"},

    /* monocle */
    {"monocle shows the newest window", "one", "open a; open b; monocle",
     "primary 1: *b 0,0 1000x600; hidden a"},
    {"or the last one that opened, when none had the focus", "one",
     "show 2; monocle; show 1; open a 2/primary tile behind; open b 2/primary tile behind; show 2",
     "primary 2: *b 0,0 1000x600; hidden a"},
    {"a focus on a hidden one leaves the other monitors alone", "desktop",
     "show 4; open a; open b; monocle; show 6; focus a; tree",
     "primary 4: *a 0,0 500x600, b 500,0 500x600; secondary 6; reference 4"},
    {"or the chosen one, at once", "desktop",
     "show 4; monitor secondary; monocle; monitor primary; open a 4/secondary tile behind; "
     "open b 4/secondary tile behind; choose a",
     "primary 4; secondary 4: a 1000,0 1000x600; reference 4; hidden b"},
    {"the tree comes back with its splits", "one",
     "open a; open b; resize a east 100; monocle; focus a; tree",
     "primary 1: *a 0,0 600x600, b 600,0 400x600"},
    {"a full tree takes one more window in monocle", "small",
     "open a; open b; open c; open d; monocle; open e",
     "primary 1: *e 0,0 200x200; hidden a b c d"},
    {"a window that moves in is in front", "desktop",
     "show 4; monitor secondary; open b; monocle; monitor primary; open a; move-toward a east",
     "primary 4; secondary 4: *a 1000,0 1000x600; reference 4; hidden b"},

    /* scratchpad */
    {"a scratchpad window opens hidden", "one", "open a; open s - scratchpad",
     "primary 1: *a 0,0 1000x600; hidden s"},
    {"it shows on the focused monitor", "desktop",
     "show 4; monitor secondary; open b; open s - scratchpad; focus s",
     "primary 4; secondary 4: b 1000,0 1000x600, *s 1250,150 500x300; reference 4"},
    {"it hides when the focus leaves", "one", "open a; open s - scratchpad; focus s; focus a",
     "primary 1: *a 0,0 1000x600; hidden s"},
    {"hiding it gives the focus back", "one",
     "open a; open b; focus a; open s - scratchpad; focus s; hide s",
     "primary 1: *a 0,0 500x600, b 500,0 500x600; hidden s"},
    {"only one shows", "one", "open s - scratchpad; open t - scratchpad; focus s; focus t",
     "primary 1: *t 250,150 500x300; hidden s"},
    {"it is above a fullscreen window", "one",
     "open a; fullscreen a; open s - scratchpad; focus s; open b",
     "primary 1: a 0,0 1000x600, *s 250,150 500x300, ~b 500,0 500x600"},
    {"after it an empty subspace has the focus again", "desktop",
     "show 4; open a; unplug secondary; go 4/secondary; open s - scratchpad; focus s; hide s",
     "primary 4: a 0,0 1000x600; reference 4; hidden s"},
    {"and the next window opens there", "desktop",
     "show 4; open a; unplug secondary; go 4/secondary; open s - scratchpad; focus s; hide s; open "
     "b; "
     "plug secondary",
     "primary 4: a 0,0 1000x600; secondary 4: *b 1000,0 1000x600; reference 4; hidden s"},
    {"also while it shows", "desktop",
     "show 4; open a; unplug secondary; go 4/secondary; open s - scratchpad; focus s; open b; "
     "plug secondary",
     "primary 4: a 0,0 1000x600; secondary 4: *b 1000,0 1000x600; reference 4; hidden s"},
    {"it can join the tiles", "one", "open a; open s - scratchpad; focus s; tile s",
     "primary 1: a 0,0 500x600, *s 500,0 500x600"},
    {"a tile can become one", "one", "open a; open b; scratchpad b",
     "primary 1: *a 0,0 1000x600; hidden b"},
    {"it moves to the next monitor on an unplug", "desktop",
     "show 4; monitor secondary; open s - scratchpad; focus s; unplug secondary",
     "primary 4: *s 250,150 500x300; reference 4"},
    {"it stays while a dialog of it has the focus", "one",
     "open a; open s - scratchpad; focus s; open d - float of-s",
     "primary 1: a 0,0 1000x600, s 250,150 500x300, *d 250,120 500x360"},
    {"the dialog gives the focus back to it", "one",
     "open a; open s - scratchpad; focus s; open d - float of-s; close d",
     "primary 1: a 0,0 1000x600, *s 250,150 500x300"},
    {"it hides when the user goes to its monitor", "one",
     "open a; open s - scratchpad; focus s; monitor primary",
     "primary 1: *a 0,0 1000x600; hidden s"},
    {"it shows again when the only monitor is back", "one",
     "open a; open s - scratchpad; focus s; unplug primary; plug primary",
     "primary 1: a 0,0 1000x600, *s 250,150 500x300"},
    {"not when it hid while the monitor was away", "one",
     "open a; open s - scratchpad; focus s; unplug primary; hide s; plug primary",
     "primary 1: *a 0,0 1000x600; hidden s"},
    {"it does not count as the last window", "one",
     "open a; open b; open s - scratchpad; focus s; focus b; last a",
     "primary 1: a 0,0 500x600, "
     "*b 500,0 500x600; hidden s"},

    /* sticky */
    {"a sticky window shows on each workspace", "one", "open a; sticky a; show 2; open b",
     "primary 2: a 250,120 500x360, *b 0,0 1000x600"},
    {"alone on another workspace it has the focus", "one", "open a; sticky a; show 2",
     "primary 2: *a 250,120 500x360"},
    {"a window there comes first", "one", "show 2; open b; show 1; open a; sticky a; show 2",
     "primary 2: *b 0,0 1000x600, a 250,120 500x360"},
    {"after the last one there it has the focus", "one",
     "show 2; open b; show 1; open a; sticky a; show 2; close b", "primary 2: *a 250,120 500x360"},
    {"it does not count as used there", "one", "open a; open b; sticky a; focus b; show 2; show 1",
     "primary 1: a 250,120 500x360, *b 0,0 1000x600"},
    {"the next window still opens there", "one", "open a; sticky a; show 2; open b; show 1",
     "primary 1: *a 250,120 500x360; hidden b"},
    {"the user can focus it there, and windows still open there", "one",
     "open a; sticky a; show 2; focus a; open b; show 1; show 2",
     "primary 2: a 250,120 500x360, *b 0,0 1000x600"},
    {"it stays where it is seen when it ends", "one",
     "open a; sticky a; show 2; sticky a off; show 1", "primary 1; hidden a"},
    {"a tiled sticky window ends it there", "one", "open a; sticky a; show 2; tile a; show 1",
     "primary 1; hidden a"},
    {"a tile that was sticky returns to its place", "one",
     "open a; open b; sticky a; show 2; show 1; sticky a off; tile a",
     "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"fullscreen pauses it", "one", "open a; sticky a; fullscreen a; seen a 1/primary; show 2",
     "primary 2; hidden a"},
    {"it leaves for a workspace, and the focus stays", "one",
     "open a; open b; focus a; open s - scratchpad; leave s 1",
     "primary 1: *a 0,0 500x300, b 500,0 500x600, s 0,300 500x300"},
    {"for a hidden one too", "one", "open a; open s - scratchpad; leave s 2",
     "primary 1: *a 0,0 1000x600; hidden s"},
    {"with the focus", "one", "open a; open s - scratchpad; focus s; leave s 2",
     "primary 1: *a 0,0 1000x600; hidden s"},
    {"on a canvas the view stays", "one",
     "canvas; open a; open b; open c; open s - scratchpad; focus a; view -250 0; "
     "leave s 1",
     "primary 1: *a 250,0 500x600, b 750,0 500x600; hidden c s"},
    {"only one that is in the scratchpad leaves it", "one", "open a; refused leave a 2",
     "primary 1: *a 0,0 1000x600"},
    {"after the scratchpad it is a tile that stays", "one",
     "open a; sticky a; scratchpad a; tile a; show 2; seen a 1/primary", "primary 2; hidden a"},
    {"it stays a tile when the user ends sticky there", "one",
     "open a; sticky a; scratchpad a; tile a; sticky a off", "primary 1: *a 0,0 1000x600"},
    {"and sticky again once it floats", "one",
     "open a; sticky a; scratchpad a; tile a; float a; show 2", "primary 2: *a 250,120 500x360"},
    {"it follows its subspace on an unplug", "desktop",
     "show 6; open a; sticky a; show 4; unplug secondary",
     "primary 4: *a 250,120 500x360; reference 4"},

    /* any */
    {"any opens where you are", "any", "open a; plug secondary; monitor secondary; show 2; open b",
     "primary 1: a 0,0 1000x600; secondary 2: *b 1000,0 1000x600"},
    {"and stays there", "any",
     "open a; plug secondary; monitor secondary; show 2; open b; focus a; show 2",
     "primary 1: a 0,0 1000x600; secondary 2: *b 1000,0 1000x600"},
    {"also when it is hidden there", "any",
     "open a; show 2; plug secondary; monitor secondary; show 1",
     "primary 1: *a 0,0 1000x600; secondary -"},
    {"a window opens on a blank monitor", "any", "plug secondary; monitor secondary; open a",
     "primary 1; secondary 2: *a 1000,0 1000x600"},
    {"in a workspace that was a guest elsewhere too", "any",
     "plug secondary; monitor secondary; open a; close a; unplug secondary; plug reference; "
     "monitor reference; open b",
     "primary 1; reference 2: *b 2000,0 500x400"},
    {"also on a monitor that a line names", "guest-any",
     "plug secondary; monitor secondary; open a", "primary 1; secondary 2: *a 1000,0 1000x600"},
    {"a window goes to a workspace that is not open", "any", "open a; send a 2",
     "primary 1; hidden a"},
    {"an unplug takes it to another monitor", "any",
     "plug secondary; monitor secondary; show 2; open a; unplug secondary; show 2",
     "primary 2: *a 0,0 1000x600"},
    {"and it returns, also after it was shown there", "any",
     "plug secondary; monitor secondary; show 2; open a; unplug secondary; show 2; plug secondary",
     "primary 1; secondary 2: *a 1000,0 1000x600"},
    {"a window opens in it while all monitors are away", "any",
     "unplug primary; open a; send a 2; plug primary; show 2", "primary 2: *a 0,0 1000x600"},

    /* reload */
    {"the same config moves nothing", "desktop",
     "show 4; open a; open b 4/secondary; open c; resize a east 100; reload desktop",
     "primary 4: a 0,0 600x600, *c 600,0 400x600; secondary 4: b 1000,0 1000x600; reference 4"},
    {"also not while a monitor is away", "desktop",
     "show 4; open a; open b 4/secondary; unplug secondary; reload desktop; plug secondary",
     "primary 4: *a 0,0 1000x600; secondary 4: b 1000,0 1000x600; reference 4"},
    {"a dropped subspace gives its windows to the first one", "desktop",
     "show 4; open a; open b 4/secondary; reload no-4b",
     "primary 4: *a 0,0 500x600, b 500,0 500x600; secondary -; reference 4"},
    {"and each cell then has the same share", "desktop",
     "show 4; open a; open b; open c 4/secondary; reload no-4b",
     "primary 4: a 0,0 334x600, *b 334,0 333x600, c 667,0 333x600; secondary -; reference 4"},
    {"but the ratios in each tree stay", "desktop",
     "show 4; open a; open b; ratio a 0.3; open c 4/secondary; reload no-4b",
     "primary 4: a 0,0 200x600, *b 200,0 467x600, c 667,0 333x600; secondary -; reference 4"},
    {"and its empty cells go along", "desktop",
     "show 4; open a; monitor secondary; empty stay; reload no-4b",
     "primary 4: a 0,0 500x600, -500,0 500x600; secondary -; reference 4"},
    {"a dropped workspace gives them to the one before it, which then shows", "desktop",
     "show 3; open a; reload one", "primary 2: *a 0,0 1000x600; secondary -; reference -"},
    {"or to the first one", "one", "open a; show 2; open b; show 1; reload second",
     "primary 2: *a 500,0 500x600, b 0,0 500x600"},
    {"without a window the monitor shows what it showed before", "one",
     "reload three; show 2; show 1; show 3; reload one", "primary 1"},
    {"a line for another workspace stays on the monitor", "one",
     "show 2; open a; show 1; show 2; reload renamed", "primary 9: *a 0,0 1000x600"},
    {"also when the monitor shows another one", "one",
     "open a; show 2; open b; show 1; reload renamed", "primary 1: *a 0,0 1000x600; hidden b"},
    {"subspaces share a monitor in the order of the lines", "desktop",
     "show 4; open a; open b 4/secondary; unplug secondary; reload turned",
     "primary 4: *a 500,0 500x600, b 0,0 500x600; reference -"},
    {"a line that turns to any stays where it is", "desktop",
     "show 4; open a; open b 4/secondary; reload 4-any",
     "primary 4: *a 0,0 1000x600; secondary 4: b 1000,0 1000x600; reference -"},
    {"a line that turns from any goes to its monitor", "any",
     "plug secondary; monitor secondary; show 2; open b; reload one",
     "primary 1; secondary -; hidden b"},
    {"subspaces of each can go", "laptop", "open a; plug primary; open b 1/primary; reload no-each",
     "laptop 1: *a -1000,0 500x600, b -500,0 500x600; primary -"},
    /* Tabs: several windows in one cell. */
    {"tabs: one cell shows one window", "one", "tabs on; open a; open b; tab a b; row a b|a",
     "primary 1: *b 0,0 1000x600; hidden a"},
    {"the one with the focus", "one", "tabs on; open a; open b; tab a b; focus a; row a b|a",
     "primary 1: *a 0,0 1000x600; hidden b"},
    {"not without the setting", "one", "open a; open b; refused tab a b",
     "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"in front of another one", "one", "tabs on; open a; open b; tab a b 0; row a a|b",
     "primary 1: *b 0,0 1000x600; hidden a"},
    {"another place in the row", "one",
     "tabs on; open a; open b; tab a b; open c; row a b|c|a; tab b b 9; row a c|a|b; refused tab b "
     "b 2; tab b c 0; row a b|c|a; refused tab b b 0",
     "primary 1: *c 0,0 1000x600; hidden a b"},
    {"after another one of the row", "one",
     "tabs on; open a; open b; tab a b; open c; tab b a; row a c|a|b; refused tab b a",
     "primary 1: *c 0,0 1000x600; hidden a b"},
    {"a new window joins them", "one", "tabs on; open a; open b; tab a b; open c; row c b|c|a",
     "primary 1: *c 0,0 1000x600; hidden a b"},
    {"beside them with the other setting", "one", "tabs beside; open a; open b; tab a b; open c",
     "primary 1: b 0,0 500x600, *c 500,0 500x600; hidden a"},
    {"one window is no tabs", "one", "tabs on; open a; open b; row b b",
     "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"a preselected space goes first", "one",
     "tabs on; open a; open b; tab a b; preselect b west 0.3; open c",
     "primary 1: b 300,0 700x600, *c 0,0 300x600; hidden a"},
    {"the next one shows when one closes", "one",
     "tabs on; open a; open b; open c; tab a b; tab c b; focus a; focus c; close c; row a b|a",
     "primary 1: *a 0,0 1000x600; hidden b"},
    {"the last one has the cell", "one", "tabs on; open a; open b; tab a b; close b",
     "primary 1: *a 0,0 1000x600"},
    {"a tab moves out", "one", "tabs on; open a; open b; tab a b; move-toward b west",
     "primary 1: a 500,0 500x600, *b 0,0 500x600"},
    {"also a hidden one, down", "one", "tabs on; open a; open b; tab a b; move-toward a south",
     "primary 1: a 0,300 1000x300, *b 0,0 1000x300"},
    {"beside its own cell", "one", "tabs on; open a; open b; tab a b; next-to b a",
     "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"beside another window", "one", "tabs on; open a; open b; open c; tab a b; beside a c north",
     "primary 1: a 0,300 1000x150, b 0,0 1000x300, *c 0,450 1000x150"},
    {"to another desktop", "one", "tabs on; open a; open b; tab a b; send b 2; row b b",
     "primary 1: *a 0,0 1000x600; hidden b"},
    {"two tabs change places", "one", "tabs on; open a; open b; tab a b; swap a b; row a a|b",
     "primary 1: *b 0,0 1000x600; hidden a"},
    {"a tab and a window change places", "one",
     "tabs on; open a; open b; open c; tab a b; swap b c; row a c|a; row b b",
     "primary 1: b 0,300 1000x300, *c 0,0 1000x300; hidden a"},
    {"a hidden tab and a window", "one",
     "tabs on; open a; open b; open c; tab a b; swap a c; row c b|c",
     "primary 1: a 0,300 1000x300, *c 0,0 1000x300; hidden b"},
    {"a tab goes to an empty cell", "one",
     "tabs on; open a; open b; tab a b; empty void a; swap b e1; row b b",
     "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"all of them go round", "one",
     "tabs on; open a; open b; open c; tab a b; circulate forward; row a b|a",
     "primary 1: b 0,300 1000x300, *c 0,0 1000x300; hidden a"},
    {"one that floats comes back to its place", "one",
     "tabs on; open a; open b; open c; tab a b; tab c b 1; row a b|c|a; float c; row a b|a; tile "
     "c; row a b|c|a",
     "primary 1: *c 0,0 1000x600; hidden a b"},
    {"all of them float", "one",
     "tabs on; open a; open b; tab a b; float a; float b; tile a; row a a",
     "primary 1: a 0,0 1000x600, *b 250,120 500x360"},
    {"a minimized one is not there", "one",
     "tabs on; open a; open b; open c; tab a b; tab c b; conceal c; row a b|a; conceal c off; row "
     "a b|c|a",
     "primary 1: *b 0,0 1000x600; hidden a c"},
    {"the leaves have all of them", "one",
     "tabs on; open a; open b; open c; tab a b; conceal a; parts b|a|c",
     "primary 1: b 0,0 1000x300, *c 0,300 1000x300; hidden a"},
    {"without the setting each gets a cell", "one",
     "tabs on; open a; open b; open c; tab a c; tab b c; tabs off; parts c|b|a",
     "primary 1: a 500,0 500x600, b 0,300 500x300, *c 0,0 500x300"},
    {"fullscreen", "one",
     "tabs on; open a; open b; tab a b; fullscreen b; row a b|a; fullscreen b off",
     "primary 1: *b 0,0 1000x600; hidden a"},
    {"another one ends maximized", "one",
     "tabs on; open a; open b; open c; tab a b; maximize b; focus a",
     "primary 1: *a 0,0 1000x300, c 0,300 1000x300; hidden b"},
    {"a maximized one shows", "one",
     "tabs on; open a; open b; open c; tab a b; focus c; maximize a",
     "primary 1: *a 0,0 1000x600; hidden b c"},
    {"monocle has the newest of all", "one",
     "tabs on; open a; open b; open c; tab a b; monocle; focus a",
     "primary 1: *a 0,0 1000x600; hidden b c"},
    {"a column of tabs", "one",
     "tabs on; columns; open a; open b; open c; tab a b; move-toward c west; width a 0.8",
     "primary 1: b 500,0 800x600, *c 0,0 500x600; hidden a"},
    {"out of a column", "one", "tabs on; columns; open a; open b; tab a b; move-toward a south",
     "primary 1: a 0,300 500x300, *b 0,0 500x300"},
    {"on a canvas all have one spot", "one",
     "tabs on; canvas; open a; open b; tab a b; focus a; open c",
     "primary 1: *c 500,0 500x600; hidden a b"},
    {"a tab leaves on a canvas", "one",
     "tabs on; canvas; open a; open b; open c; tab a b; move-toward a south; focus a",
     "primary 1: *a 0,0 500x600; hidden b c"},
    {"and a drop", "one", "tabs on; canvas; open a; open b; tab a b; drop a 100,100 300x300",
     "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"a hidden tab and a window there", "one",
     "tabs on; canvas; open a; open b; open c; tab a b; move-toward c south; swap a c; row c b|c",
     "primary 1: *c 0,0 500x600; hidden a b"},
    {"a new size for all", "one",
     "tabs on; canvas; open a; open b; tab a b; side a east 100; focus a",
     "primary 1: *a 400,0 600x600; hidden b"},
    {"a cell goes past another one with all its tabs", "one",
     "tabs on; open a; open b; open c; tab a b; focus a; move-toward c north; row a b|a",
     "primary 1: *a 0,300 1000x300, c 0,0 1000x300; hidden b"},
};

/* What happens when monitors leave and return: each group is one rule. */
static const struct test_case MONITOR_CASES[] = {
    /* its monitor is unplugged: the next connected choice, with the tree intact */
    {"its workspace is hidden there when another one shows", "desktop",
     "show 4; open a; monitor secondary; show 6; open s; unplug secondary",
     "primary 4: *a 0,0 1000x600; reference 4; hidden s"},
    {"the user can show it there", "desktop",
     "show 4; open a; monitor secondary; show 6; open s; unplug secondary; show 6",
     "primary 6: *s 0,0 1000x600; reference 4; hidden a"},
    {"each monitor of a chain hands on what it has", "dock",
     "show 4; open a; open b 4/primary; open c 4/secondary; unplug secondary",
     "laptop 4: *a -1000,0 1000x600; primary 4: b 0,0 500x600, c 500,0 500x600"},
    {"also when the next one goes too", "dock",
     "show 4; open a; open b 4/primary; open c 4/secondary; unplug secondary; unplug primary",
     "laptop 4: *a -1000,0 333x600, b -667,0 333x600, c -334,0 334x600"},
    {"a floating window is pulled into a smaller monitor", "any",
     "open a - float; box a 700,400 300x200; plug reference; unplug primary",
     "reference 1: *a 2200,200 300x200"},
    {"and has its old box after the return", "any",
     "open a - float; box a 700,400 300x200; plug reference; unplug primary; plug primary",
     "primary 1: *a 700,400 300x200; reference -"},
    {"also one that hangs over the edge", "any",
     "open a - float; box a -50,100 300x200; plug reference; unplug primary; plug primary",
     "primary 1: *a -50,100 300x200; reference -"},
    {"also after two times, with odd numbers", "any",
     "open a - float; box a 701,399 301x199; plug reference; unplug primary; plug primary; "
     "unplug primary; plug primary",
     "primary 1: *a 701,399 301x199; reference -"},
    {"one that is too large for the smaller monitor is all of it", "any",
     "open a - float; box a 101,51 801x501; plug reference; unplug primary",
     "reference 1: *a 2000,0 500x400"},
    {"and has its old size after the return", "any",
     "open a - float; box a 101,51 801x501; plug reference; unplug primary; plug primary; unplug "
     "primary; plug primary",
     "primary 1: *a 101,51 801x501; reference -"},
    {"a size that the client takes meanwhile is its own at home, around the same middle", "any",
     "open a - float; box a 700,400 300x200; plug reference; unplug primary; size a 100x120; "
     "plug primary",
     "primary 1: *a 800,440 100x120; reference -"},
    {"on the smaller monitor its middle stays too", "any",
     "open a - float; box a 350,200 300x200; plug reference; unplug primary; size a 100x120",
     "reference 1: *a 2200,140 100x120"},
    {"a box that it gets while no monitor is here is on its own one", "one",
     "open a - float; box a 100,100 300x200; unplug primary; box a 200,110 300x200; plug primary",
     "primary 1: *a 200,110 300x200"},
    {"but a box that the user gives it meanwhile goes home with it, with the same share", "any",
     "open a - float; box a 700,400 300x200; plug reference; unplug primary; box a 2050,100 "
     "300x200; plug primary",
     "primary 1: *a 250,200 300x200; reference -"},
    {"a floating window that the user moves on has the same share there, and after a replug",
     "desktop",
     "show 4; open a 4/reference float; box a 2250,100 100x100; unplug reference; send a "
     "4/secondary; unplug secondary; plug secondary",
     "primary 4; secondary 4: *a 1550,175 100x100"},

    /* that monitor shows the same workspace: both subspaces share it */
    {"a subspace moves whole and shares the monitor", "desktop",
     "show 4; open a; open b 4/secondary; open c 4/secondary; unplug secondary",
     "primary 4: *a 0,0 500x600, b 500,0 250x600, c 750,0 250x600; reference 4"},
    {"an empty subspace takes no space", "desktop",
     "show 4; open a; unplug secondary; unplug reference", "primary 4: *a 0,0 1000x600"},
    {"a floating window comes along", "desktop",
     "show 4; open a; open b 4/secondary; open f 4/secondary float; unplug secondary",
     "primary 4: *a 0,0 500x600, b 500,0 500x600, f 250,120 500x360; reference 4"},
    {"and all return", "desktop",
     "show 4; open a; open b 4/secondary; open f 4/secondary float; unplug secondary; plug "
     "secondary",
     "primary 4: *a 0,0 1000x600; secondary 4: b 1000,0 1000x600, f 1250,120 500x360; reference 4"},

    {"the focus stays in the subspace of a window that closes", "desktop",
     "show 4; open a; open b 4/secondary; open c 4/secondary; unplug secondary; focus b; focus a; "
     "focus c; close c",
     "primary 4: a 0,0 500x600, *b 500,0 500x600; reference 4"},
    {"until that is empty", "desktop",
     "show 4; open a; open b 4/secondary; unplug secondary; focus b; close b",
     "primary 4: *a 0,0 1000x600; reference 4"},
    {"a swap of the two exchanges the windows, and the subspace goes home with the other ones",
     "desktop",
     "show 4; open a; open b 4/secondary; unplug secondary; swap-subspaces 4/primary 4/secondary; "
     "plug secondary",
     "primary 4: b 0,0 1000x600; secondary 4: *a 1000,0 1000x600; reference 4"},
    {"a floating one that it gives to the monitor stays there with its share", "desktop",
     "show 4; open a 4/reference float; box a 2250,100 100x100; unplug reference; swap-subspaces "
     "4/primary 4/reference; plug reference",
     "primary 4: *a 550,175 100x100; secondary 4; reference 4"},
    {"a user who goes to an empty one opens a window there", "desktop",
     "show 4; open a; unplug secondary; go 4/secondary; open b; plug secondary",
     "primary 4: a 0,0 1000x600; secondary 4: *b 1000,0 1000x600; reference 4"},
    {"the other monitors keep their workspace when it shows already", "desktop",
     "show 4; monitor secondary; show 6; go 4/primary", "primary 4; secondary 6; reference 4"},
    {"a fullscreen window in front of it keeps the focus", "desktop",
     "show 4; open a; fullscreen a; unplug secondary; go 4/secondary",
     "primary 4: *a 0,0 1000x600; reference 4"},
    {"and no window has the focus before that", "desktop",
     "show 4; open a; unplug secondary; go 4/secondary", "primary 4: a 0,0 1000x600; reference 4"},

    /* no choice is connected: parked */
    {"a parked window is still listed", "desktop",
     "show 4; open a; open b 4/secondary; unplug primary",
     "secondary 4: *b 1000,0 1000x600; reference 4; parked a"},
    {"it cannot have the focus", "desktop",
     "show 4; open a; open b 4/secondary; focus b; unplug primary; refused focus a; plug primary",
     "primary 4: a 0,0 1000x600; secondary 4: *b 1000,0 1000x600; reference 4"},
    {"nor can its monitor", "desktop",
     "show 4; open a; open b 4/secondary; focus b; unplug primary; refused monitor primary",
     "secondary 4: *b 1000,0 1000x600; reference 4; parked a"},
    {"it can be moved out", "desktop",
     "show 4; open a; open b 4/secondary; unplug primary; send a 4/secondary",
     "secondary 4: a 1500,0 500x600, *b 1000,0 500x600; reference 4"},
    {"and a window can be moved in", "desktop",
     "show 4; open a; open b 4/secondary; unplug primary; send b 4/primary; plug primary",
     "primary 4: a 0,0 500x600, b 500,0 500x600; secondary 4; reference 4"},

    /* a window opens while away: it joins the subspace of the focused window and travels with it */
    {"a window that opens in the moved subspace goes home with it", "desktop",
     "show 4; open a; open b 4/secondary; unplug secondary; focus b; open c; plug secondary",
     "primary 4: a 0,0 1000x600; secondary 4: b 1000,0 1000x300, *c 1000,300 1000x300; reference "
     "4"},
    {"a window that opens beside it stays", "desktop",
     "show 4; open a; open b 4/secondary; unplug secondary; focus a; open c; plug secondary",
     "primary 4: a 0,0 1000x300, *c 0,300 1000x300; secondary 4: b 1000,0 1000x600; reference 4"},

    /* a window moves to another subspace: it stays there */
    {"a window that the user moved stays", "desktop",
     "show 4; open a; open b 4/secondary; unplug secondary; send b 4/primary; plug secondary",
     "primary 4: *a 0,0 1000x300, b 0,300 1000x300; secondary 4; reference 4"},
    {"also when it went beside another one", "desktop",
     "show 4; open a; open b 4/secondary; unplug secondary; beside b a west; plug secondary",
     "primary 4: *a 500,0 500x600, b 0,0 500x600; secondary 4; reference 4"},
    {"until the user moves it back", "desktop",
     "show 4; open a; open b 4/secondary; unplug secondary; send b 4/primary; plug secondary; send "
     "b 4/secondary",
     "primary 4: *a 0,0 1000x600; secondary 4: b 1000,0 1000x600; reference 4"},

    /* the workspace changes while away: the missing monitor returns to what it showed */
    {"the returning monitor shows its own workspace", "desktop",
     "show 4; open a; monitor secondary; show 6; open s; unplug secondary; show 1; show 2; plug "
     "secondary",
     "primary 2; secondary 6: s 1000,0 1000x600; reference 4; hidden a"},
    {"and the other one goes back to what it showed before", "desktop",
     "show 4; open a; monitor secondary; show 6; open s; unplug secondary; show 6; plug secondary",
     "primary 4: a 0,0 1000x600; secondary 6: *s 1000,0 1000x600; reference 4"},

    /* the monitor returns on any connector: the subspace goes back with its changes */
    {"it returns on any connector", "desktop",
     "show 4; open a; open b 4/secondary; unplug secondary; plug secondary HDMI-1",
     "primary 4: *a 0,0 1000x600; secondary 4: b 1000,0 1000x600; reference 4"},
    {"two monitors return on the connector of the other", "desktop",
     "show 4; open b 4/secondary; open c 4/reference; unplug secondary; unplug reference; plug "
     "secondary DP-3; plug reference DP-2",
     "primary 4; secondary 4: b 1000,0 1000x600; reference 4: c 2000,0 500x400"},
    {"a split that changed while away stays changed", "desktop",
     "show 4; open a; open b 4/secondary; open c 4/secondary; unplug secondary; resize b east 100; "
     "plug secondary",
     "primary 4: *a 0,0 1000x600; secondary 4: b 1000,0 700x600, c 1700,0 300x600; reference 4"},
    {"a chain returns in the other order", "dock",
     "show 4; open a; open b 4/primary; open c 4/secondary; unplug secondary; unplug primary; plug "
     "secondary",
     "laptop 4: *a -1000,0 500x600, b -500,0 500x600; secondary 4: c 1000,0 1000x600"},
    {"or in the same one", "dock",
     "show 4; open a; open b 4/primary; open c 4/secondary; unplug secondary; unplug primary; plug "
     "primary",
     "laptop 4: *a -1000,0 1000x600; primary 4: b 0,0 500x600, c 500,0 500x600"},

    /* every monitor goes away: all parked, and the first one back takes only what lists it */
    {"nothing is lost without a monitor", "desktop",
     "show 4; open a; open b 4/secondary; open c 4/reference; unplug reference; unplug secondary; "
     "unplug primary",
     "; parked a b c"},
    {"the first one back takes its own subspace", "desktop",
     "show 4; open a; open b 4/secondary; open c 4/reference; unplug reference; unplug secondary; "
     "unplug primary; plug reference",
     "reference 4: *c 2000,0 500x400; parked a b"},
    {"or all that list it", "desktop",
     "show 4; open a; open b 4/secondary; open c 4/reference; unplug reference; unplug secondary; "
     "unplug primary; plug primary",
     "primary 4: *a 0,0 333x600, b 333,0 333x600, c 666,0 334x600"},
    {"a window that opens meanwhile joins the last focused one", "desktop",
     "show 4; open a; open b 4/secondary; unplug reference; unplug primary; unplug secondary; open "
     "d; plug primary",
     "primary 4: a 0,0 250x600, b 500,0 500x600, *d 250,0 250x600"},
    {"a closed lid, then the dock goes and the lid opens", "dock",
     "show 4; open a; open b 4/primary; unplug laptop; unplug secondary; unplug primary; plug "
     "laptop",
     "laptop 4: *a -1000,0 500x600, b -500,0 500x600"},

    /* an unknown monitor appears: each line gives it subspaces, else it is blank */
    {"a new external monitor gets its subspaces", "laptop",
     "open a; plug primary; monitor primary; open b",
     "laptop 1: a -1000,0 1000x600; primary 1: *b 0,0 1000x600"},
    {"they fold onto the laptop", "laptop",
     "open a; plug primary; open b 1/primary; unplug primary",
     "laptop 1: *a -1000,0 500x600, b -500,0 500x600"},
    {"a monitor with its own line gets only that one", "laptop", "plug tv", "laptop 1; tv 2"},
    {"a monitor without a line is blank", "one", "plug secondary", "primary 1; secondary -"},
    {"the laptop panel is not external", "one", "plug laptop; plug secondary; reload only-each",
     "primary 1; laptop -; secondary 1"},
    {"a guest does not replace what the monitor shows", "one",
     "plug secondary; reload guest; unplug primary", "secondary 2"},
    {"it keeps its subspaces when it returns", "laptop",
     "open a; plug secondary; open b 1/secondary; unplug secondary; plug secondary DP-7",
     "laptop 1: *a -1000,0 1000x600; secondary 1: b 1000,0 1000x600"},
    {"alone, it serves the session", "laptop",
     "open a; unplug laptop; plug secondary; open b; send a 1/secondary",
     "secondary 1: a 1500,0 500x600, *b 1000,0 500x600"},
    {"a window opens an empty workspace there", "one", "open a; plug tv; monitor tv; open b",
     "primary 1: a 0,0 1000x600; tv 2: *b -2000,0 1000x600"},
    {"not one with a window in it", "desktop", "open a; show 3; plug tv; monitor tv; open b",
     "primary 3; secondary 4; reference 4; tv 2: *b -2000,0 1000x600; hidden a"},
    {"unless each one has a window", "one", "open a; open b 2/primary; plug tv; monitor tv; open c",
     "primary 1: a 0,0 1000x600; tv 2: b -2000,0 500x600, *c -1500,0 500x600"},
    {"with none left, the window goes to another monitor", "one",
     "plug tv; monitor tv; show 2; plug secondary; monitor secondary; open a",
     "primary 1: *a 0,0 1000x600; tv 2; secondary -"},
    {"it shows a workspace that the user opens there", "one",
     "open a; plug tv; monitor tv; show 2; open b",
     "primary 1: a 0,0 1000x600; tv 2: *b -2000,0 1000x600"},
    {"and the next one", "desktop", "show 4; plug tv; monitor tv; show 7; open b; show 8",
     "primary 4; secondary 4; reference 4; tv 8; hidden b"},
    {"also a parked one", "desktop", "open a; plug tv; unplug primary; monitor tv; show 1",
     "secondary 4; reference 4; tv 1: *a -2000,0 1000x600"},
    {"one that is visible elsewhere stays there", "one", "open a; plug tv; monitor tv; show 1",
     "primary 1: *a 0,0 1000x600; tv -"},
    {"what the user opened there goes home while it is away", "one",
     "plug tv; monitor tv; show 2; open b; unplug tv; show 2", "primary 2: *b 0,0 1000x600"},
    {"and returns with it", "one",
     "open a; plug tv; monitor tv; show 2; open b; unplug tv; plug tv",
     "primary 1: a 0,0 1000x600; tv 2: *b -2000,0 1000x600"},
    {"a line with each lists it too", "one",
     "plug secondary; reload only-each; monitor secondary; show 2", "primary 2; secondary 1"},
    {"it goes home for good when a line lists the monitor", "one",
     "open a; plug tv; monitor tv; show 2; open b; reload tv-line; show 1; monitor tv",
     "primary 1: a 0,0 1000x600; tv 3; hidden b"},

    /* the primary monitor is the first choice for any */
    {"what is open anywhere goes to the primary monitor", "any",
     "plug secondary; plug tv; primary secondary; monitor tv; show 2; open a; unplug tv",
     "primary 1; secondary 2: *a 1000,0 1000x600"},
    {"and to the first one while that is away", "any",
     "plug secondary; plug tv; primary secondary; monitor tv; show 2; open a; unplug tv; "
     "unplug secondary",
     "primary 1; hidden a"},
    {"a monitor that shale does not know is not the primary one", "one", "refused primary nothing",
     "primary 1"},

    /* no line lists a connected monitor: the lines act as if they end with any */
    {"alone, it gets all subspaces", "one", "open a; unplug primary; plug tv",
     "tv 1: *a -2000,0 1000x600"},
    {"each workspace can be used there", "desktop",
     "unplug primary; unplug secondary; unplug reference; plug tv; show 7; open a; show 4; open b",
     "tv 4: *b -2000,0 1000x600; hidden a"},
    {"they go home when a listed monitor returns", "one",
     "open a; unplug primary; plug tv; show 2; open b; plug primary",
     "primary 1: a 0,0 1000x600; tv -; hidden b"},
    {"of two, the first one gets them", "one", "open a; plug tv; plug secondary; unplug primary",
     "tv 1: *a -2000,0 1000x600; secondary -"},
    {"then the other one", "one", "open a; plug tv; plug secondary; unplug primary; unplug tv",
     "secondary 1: *a 1000,0 1000x600"},
    {"they join what the user opened there", "one",
     "open a; plug tv; monitor tv; show 2; open b; unplug primary",
     "tv 2: *b -2000,0 1000x600; hidden a"},
    {"and leave it there", "one",
     "open a; plug tv; monitor tv; show 2; open b; unplug primary; show 1; plug primary",
     "primary 1: *a 0,0 1000x600; tv 2: b -2000,0 1000x600"},
    {"a reload that lists no connected monitor loses nothing", "one",
     "open a; open b; reload no-each", "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"lines that end with any do the same", "one", "reload or-any; open a; unplug primary; plug tv",
     "tv 1: *a -2000,0 1000x600"},
    {"a window that is older than the first monitor shows on it", "none", "open a; plug primary",
     "primary 1: *a 0,0 1000x600"},

    /* the config drops a subspace: its windows move to the first one of the workspace */
    {"also while its monitor is away", "desktop",
     "show 4; open a; open b 4/secondary; unplug secondary; reload no-4b; plug secondary",
     "primary 4: *a 0,0 1000x300, b 0,300 1000x300; secondary -; reference 4"},
    {"or names another monitor for it", "desktop",
     "show 4; open a; open b 4/secondary; unplug secondary; reload 4b-moves; plug secondary",
     "primary 4: *a 0,0 1000x600; secondary -; reference 4: b 2000,0 500x400"},

    /* sleep: all monitors go and return, and nothing changes */
    {"a tree and its preselection are as before", "one",
     "open a; open b; resize a east 100; preselect b south 0.3; unplug primary; plug primary; open "
     "c",
     "primary 1: a 0,0 600x600, b 600,0 400x180, *c 600,180 400x420"},
    {"each monitor shows what it showed, in any order", "desktop",
     "show 4; open a; open b 4/secondary; monitor secondary; show 6; open s; monitor reference; "
     "show "
     "8; open r; focus s; unplug primary; unplug secondary; unplug reference; plug reference; plug "
     "secondary; plug primary",
     "primary 4: a 0,0 1000x600; secondary 6: *s 1000,0 1000x600; reference 8: r 2000,0 500x400; "
     "hidden b"},

    /* two displays with the same identity */
    {"two displays with one identity stay distinct", "one",
     "twin DP-8 left; twin DP-9 right; unplug left; unplug right; twin DP-9 again; twin DP-8 more",
     "primary 1; more -; again -"},
    {"each connector keeps its windows", "any",
     "twin DP-8 left; twin DP-9 right; monitor left; show 2; open a; monitor right; show 3; open "
     "b; "
     "unplug left; unplug right; twin DP-9 right; twin DP-8 left",
     "primary 1; left 2: a 3000,0 1000x600; right 3: *b 3000,0 1000x600"},
    {"in each order", "any",
     "twin DP-8 left; twin DP-9 right; monitor left; show 2; open a; monitor right; show 3; open "
     "b; "
     "unplug left; unplug right; twin DP-8 left; twin DP-9 right",
     "primary 1; left 2: a 3000,0 1000x600; right 3: *b 3000,0 1000x600"},
    {"a third one is a new monitor", "one",
     "twin DP-8 left; twin DP-9 right; unplug left; twin DP-7 third",
     "primary 1; right -; third -"},

    /* the old focus returns, unless the user chose another one meanwhile */
    {"the focus returns with its monitor", "desktop",
     "show 4; open a; monitor secondary; show 6; open s; unplug secondary; plug secondary",
     "primary 4: a 0,0 1000x600; secondary 6: *s 1000,0 1000x600; reference 4"},
    {"not after a focus", "desktop",
     "show 4; open a; monitor secondary; show 6; open s; unplug secondary; focus a; plug secondary",
     "primary 4: *a 0,0 1000x600; secondary 6: s 1000,0 1000x600; reference 4"},
    {"nor after an open", "desktop",
     "show 4; open a; monitor secondary; show 6; open s; unplug secondary; open c; plug secondary",
     "primary 4: a 0,0 500x600, *c 500,0 500x600; secondary 6: s 1000,0 1000x600; reference 4"},
    {"nor after a close of the focused window", "desktop",
     "show 4; open a; open c; monitor secondary; show 6; open s; unplug secondary; close c; plug "
     "secondary",
     "primary 4: *a 0,0 1000x600; secondary 6: s 1000,0 1000x600; reference 4"},
    {"nor after a move of the focused window", "desktop",
     "show 4; open a; open c; monitor secondary; show 6; open s; unplug secondary; move-toward c "
     "west; plug secondary",
     "primary 4: a 500,0 500x600, *c 0,0 500x600; secondary 6: s 1000,0 1000x600; reference 4"},
    {"nor after another workspace", "desktop",
     "show 4; open a; monitor secondary; show 6; open s; unplug secondary; show 1; plug secondary",
     "primary 1; secondary 6: s 1000,0 1000x600; reference 4; hidden a"},
    {"a close after the return leaves the focus on that monitor", "desktop",
     "show 4; open a; open b 4/secondary; unplug secondary; focus b; plug secondary; close b",
     "primary 4: a 0,0 1000x600; secondary 4; reference 4"},

    /* over and over: each window stays reachable */
    {"cycles of both monitors change nothing", "desktop",
     "show 4; open a; open b 4/secondary; unplug secondary; plug secondary; unplug primary; plug "
     "primary; unplug secondary; plug secondary; unplug primary; plug primary; unplug secondary; "
     "plug secondary; unplug primary; plug primary; unplug reference; plug reference",
     "primary 4: *a 0,0 1000x600; secondary 4: b 1000,0 1000x600; reference 4"},
    {"also cycles of the chain", "dock",
     "show 4; open a; open b 4/primary; open c 4/secondary; unplug secondary; unplug primary; plug "
     "primary; plug secondary; unplug secondary; unplug primary; plug primary; plug secondary; "
     "unplug primary; unplug secondary; plug secondary; plug primary",
     "laptop 4: *a -1000,0 1000x600; primary 4: b 0,0 1000x600; secondary 4: c 1000,0 1000x600"},
};

static struct shale_display display_for(const char *name) {
	for (size_t i = 0; i < sizeof(DISPLAYS) / sizeof(DISPLAYS[0]); i++) {
		if (strcmp(DISPLAYS[i].identity, name) == 0) {
			return DISPLAYS[i];
		}
	}
	fprintf(stderr, "no display %s\n", name);
	exit(1);
}

static shale_id monitor_named(const struct shale_model *model, const char *name) {
	shale_for_each(struct shale_monitor, monitor, &model->monitors) {
		if (strcmp(monitor->key, name) == 0) {
			return monitor->id;
		}
	}
	return 0;
}

static shale_id workspace_named(const struct shale_model *model, const char *name) {
	shale_for_each(struct shale_workspace, workspace, &model->workspaces) {
		if (strcmp(workspace->name, name) == 0) {
			return workspace->id;
		}
	}
	return 0;
}

/* "4/secondary": the subspace of workspace 4 that prefers secondary, or has it as its own monitor.
 */
static shale_id subspace_named(const struct shale_model *model, const char *path) {
	const char *slash = strchr(path, '/');
	if (slash == NULL) {
		return 0;
	}
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		const struct shale_workspace *workspace =
		    shale_workspace_find(model, subspace->workspace);
		const struct shale_monitor *own = shale_monitor_find(model, subspace->own_monitor);
		const char *best = own != NULL ? own->key : subspace->preferences[0];
		if (workspace != NULL &&
		    strncmp(workspace->name, path, (size_t)(slash - path)) == 0 &&
		    strcmp(best, slash + 1) == 0) {
			return subspace->id;
		}
	}
	return 0;
}

static shale_id window_named(const struct world *world, const char *name) {
	for (int i = 0; i < world->window_count; i++) {
		if (strcmp(world->names[i], name) == 0) {
			return world->windows[i];
		}
	}
	return 0;
}

/* "e2" is the second empty cell below the node, in tree order. */
static shale_id find_empty(const struct shale_model *model, shale_id id, int *number) {
	const struct shale_node *node = shale_node_find(model, id);
	if (node == NULL || node->window != 0) {
		return 0;
	}
	if (node->first == 0) {
		return --*number == 0 ? id : 0;
	}
	shale_id found = 0;
	shale_for_each_child(child, model, node) {
		found = found != 0 ? found : find_empty(model, child->id, number);
	}
	return found;
}

/* A window, an empty cell as "e1", or the preselected space of one of them as "+a". */
/* "+a" is the space that a preselected, "e1" the first empty cell, and "a^" the split above a. */
static shale_id part_named(const struct world *world, shale_id root, const char *name) {
	size_t length = strlen(name);
	if (length > 1 && name[length - 1] == '^') {
		char below[16];
		snprintf(below, sizeof(below), "%.*s", (int)length - 1, name);
		struct shale_node_ref part =
		    shale_node_ref_find(&world->model, part_named(world, root, below));
		return shale_node_ref_find_parent(&world->model, part).id;
	}
	if (name[0] == '+') {
		shale_id owner = part_named(world, root, name + 1);
		const struct shale_window *window = shale_window_find(&world->model, owner);
		return (window != NULL ? window->node : owner) | SHALE_KIND_SPACE;
	}
	int number = name[0] == 'e' ? (int)strtol(name + 1, NULL, 10) : 0;
	return number > 0 ? find_empty(&world->model, root, &number) : window_named(world, name);
}

static void append_part(const struct world *world, struct shale_node_ref part, char *text,
			size_t size) {
	const struct shale_node *cell = shale_node_find(&world->model, part.node);
	const char *name = "e";
	for (int i = 0; i < world->window_count; i++) {
		if (cell != NULL &&
		    world->windows[i] == (part.window != 0 ? part.window : cell->window)) {
			name = world->names[i];
		}
	}
	size_t length = strlen(text);
	snprintf(text + length, size - length, "%s%s%s", length > 0 ? "|" : "",
		 part.kind == SHALE_NODE_REF_PRESELECTION ? "+" : "", name);
}

static bool plug(struct shale_model *model, struct shale_display display, const char *name) {
	shale_id id = shale_monitor_connect(model, display);
	return id != 0 && shale_monitor_set_key(model, id, name);
}

/* "4.b:secondary,primary" is a line with the key "4.b" for workspace 4. "2=9:primary" has the key 2
 * and is for workspace 9. */
static bool configure(struct shale_model *model, const char *name) {
	enum { LINES_MAX = 32 };
	char text[512], workspaces[LINES_MAX][8];
	struct shale_workspace_line rules[LINES_MAX] = {0};
	uint32_t count = 0;
	for (size_t i = 0; i < sizeof(CONFIGS) / sizeof(CONFIGS[0]); i++) {
		if (strcmp(CONFIGS[i].name, name) == 0) {
			snprintf(text, sizeof(text), "%s", CONFIGS[i].lines);
			name = NULL;
			break;
		}
	}
	if (name != NULL) {
		fprintf(stderr, "no config %s\n", name);
		exit(1);
	}
	char *rest = NULL;
	for (char *line = strtok_r(text, " ", &rest); line != NULL;
	     line = strtok_r(NULL, " ", &rest)) {
		char *names = strchr(line, ':');
		struct shale_workspace_line *rule = &rules[count];
		*names++ = '\0';
		char *workspace = strchr(line, '=');
		if (workspace != NULL) {
			*workspace++ = '\0';
		} else {
			workspace = line;
		}
		snprintf(workspaces[count], sizeof(workspaces[0]), "%.*s",
			 (int)strcspn(workspace, "."), workspace);
		rule->key = line;
		rule->workspace = workspaces[count++];
		int used = 0;
		char *more = NULL;
		for (char *word = strtok_r(names, ",", &more); word != NULL;
		     word = strtok_r(NULL, ",", &more)) {
			if (strcmp(word, "each") == 0) {
				rule->each_external = true;
			} else {
				rule->preferences[used++] = word;
			}
		}
	}
	return shale_model_configure(model, rules, count);
}

static void setup(struct shale_model *model, const char *layout) {
	shale_model_init(model);
	if (strcmp(layout, "desktop") == 0) {
		plug(model, display_for("primary"), "primary");
		plug(model, display_for("secondary"), "secondary");
		plug(model, display_for("reference"), "reference");
		configure(model, layout);
	} else if (strcmp(layout, "laptop") == 0 || strcmp(layout, "dock") == 0) {
		plug(model, display_for("laptop"), "laptop");
		if (layout[0] == 'd') {
			plug(model, display_for("primary"), "primary");
			plug(model, display_for("secondary"), "secondary");
		}
		configure(model, layout);
	} else if (strcmp(layout, "pair") == 0 || strcmp(layout, "wide") == 0 ||
		   strcmp(layout, "row3") == 0 || strcmp(layout, "other") == 0) {
		const char *second = layout[0] == 'w' ? "narrow" : "secondary";
		const char *third = layout[0] == 'r' ? "laptop" : "reference";
		plug(model, display_for("primary"), "primary");
		plug(model, display_for(second), second);
		if (layout[0] == 'r' || layout[0] == 'o') {
			plug(model, display_for(third), third);
		}
		configure(model, layout);
	} else {
		struct shale_display display = display_for("primary");
		if (strcmp(layout, "small") == 0) {
			display.area = display.box = (struct shale_box){0, 0, 200, 200};
		} else if (strcmp(layout, "panel") == 0) {
			display.area = (struct shale_box){0, 30, 1000, 570};
		}
		bool none = strcmp(layout, "none") == 0;
		if (!none) {
			plug(model, display, "primary");
		}
		configure(model, none || strcmp(layout, "any") == 0 ? "any" : "one");
	}
	shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
		subspace->settings.tabs = false; /* as the settings of shale */
	}
	shale_workspace_show(model, workspace_named(model, "1"));
}

static enum shale_direction direction_of(const char *word) {
	switch (word[0]) {
	case 'n':
		return SHALE_NORTH;
	case 'e':
		return SHALE_EAST;
	case 's':
		return SHALE_SOUTH;
	default:
		return SHALE_WEST;
	}
}

static enum shale_window_state state_of(const char *word) {
	if (strcmp(word, "float") == 0) {
		return SHALE_WINDOW_FLOATING;
	}
	if (strcmp(word, "scratchpad") == 0) {
		return SHALE_WINDOW_SCRATCHPAD;
	}
	return strcmp(word, "pseudo") == 0 ? SHALE_WINDOW_PSEUDO_TILED : SHALE_WINDOW_TILED;
}

static bool run_place_step(const struct world *world, char words[5][16], bool *answer);

static bool give_settings(struct shale_model *model, shale_id id,
			  struct shale_subspace_settings settings) {
	bool changed = shale_subspace_set_settings(model, id, settings);
	shale_model_take_settings(model);
	return changed;
}

static bool is_seen_always(const void *data, shale_id monitor) {
	return data == NULL && monitor != 0;
}

/* Runs one step. False: the model refused it. */
static bool run_words(struct world *world, char words[5][16]) {
	struct shale_model *model = &world->model;
	const char *verb = words[0];
	shale_id window = window_named(world, words[1]);
	shale_id other = window_named(world, words[2]);
	shale_id focused = model->now.focus_subspace;
	struct shale_subspace *subspace = shale_subspace_find(model, focused);
	shale_id root = subspace != NULL ? subspace->root : 0;

	const char *cell_name = window != 0 ? words[2] : words[1];
	int number = cell_name[0] == 'e' ? (int)strtol(cell_name + 1, NULL, 10) : 0;
	shale_id empty = number > 0 ? find_empty(model, root, &number) : 0;
	const struct shale_window *owner = shale_window_find(model, window);
	shale_id cell = owner != NULL ? owner->node : 0;

	if (strcmp(verb, "empty") == 0) {
		owner = shale_window_find(model, other);
		shale_id beside = owner != NULL ? owner->node : 0;
		return shale_subspace_insert_empty_cell(model, focused, beside,
							words[1][0] == 'w') != 0;
	}
	if (strcmp(verb, "split") == 0) {
		return shale_node_split_even(model, part_named(world, root, words[1]),
					     direction_of(words[2]),
					     (int)strtol(words[3], NULL, 10));
	}
	if (strcmp(verb, "wait") == 0) {
		return shale_node_set_waiting(model, empty, true);
	}
	if (strcmp(verb, "open") == 0) {
		struct shale_opening opening = {.subspace = subspace_named(model, words[2]),
						.state = state_of(words[3])};
		for (int i = 3; i < 5; i++) {
			opening.minimized |= strcmp(words[i], "hidden") == 0;
			opening.leaves_focus |= strcmp(words[i], "behind") == 0;
			if (strcmp(words[i], "spread") == 0) {
				opening.subspace = shale_subspace_find_for_tile(
				    model, focused, is_seen_always, NULL);
			}
			if (strncmp(words[i], "of-", 3) == 0) {
				opening.parent = window_named(world, words[i] + 3);
			}
		}
		shale_id id = shale_window_open(model, opening);
		snprintf(world->names[world->window_count], sizeof(world->names[0]), "%.7s",
			 words[1]);
		world->windows[world->window_count++] = id;
		return id != 0;
	}
	if (strcmp(verb, "close") == 0) {
		return shale_window_close(model, window);
	}
	if (strcmp(verb, "focus") == 0) {
		return shale_window_focus(model, window);
	}
	if (strcmp(verb, "preselect") == 0) {
		if (strcmp(words[2], "cancel") == 0) {
			return shale_node_cancel_preselect(model, cell != 0 ? cell : empty);
		}
		return shale_node_preselect(model, cell != 0 ? cell : empty, direction_of(words[2]),
					    strtod(words[3], NULL));
	}
	if (strcmp(verb, "resize") == 0) {
		enum shale_direction side = direction_of(words[2]);
		return shale_node_move_edge(
		    model, shale_node_find_edge(model, cell != 0 ? cell : empty, side, 0),
		    side == SHALE_NORTH || side == SHALE_SOUTH, (int)strtol(words[3], NULL, 10));
	}
	if (strcmp(verb, "ratio") == 0) {
		return shale_node_set_ratio(model, part_named(world, root, words[1]),
					    strtod(words[2], NULL));
	}
	if (strcmp(verb, "choose") == 0) {
		return shale_node_choose(model, part_named(world, root, words[1]));
	}
	if (strcmp(verb, "parts") == 0) { /* the leaves, in order */
		char text[64] = "";
		struct shale_node_ref part = {0};
		while ((part = shale_subspace_next_part(model, focused, part.id)).id != 0) {
			bool found = shale_node_ref_find(model, part.id).kind == part.kind;
			append_part(world, found ? part : (struct shale_node_ref){0}, text,
				    sizeof(text));
		}
		return strcmp(text, words[1]) == 0;
	}
	if (strcmp(verb, "chosen") == 0) {
		char text[64] = "";
		append_part(world, shale_subspace_find_chosen(model, focused), text, sizeof(text));
		return strcmp(text, words[1]) == 0;
	}
	if (strcmp(verb, "flip-at") == 0) {
		return shale_node_flip(model, part_named(world, root, words[1]),
				       words[2][0] == 'h' ? SHALE_TOP_BOTTOM : SHALE_LEFT_RIGHT);
	}
	if (subspace != NULL && strcmp(verb, "minimum") == 0) {
		struct shale_subspace_settings settings = subspace->settings;
		sscanf(words[1], "%dx%d", &settings.min_width, &settings.min_height);
		sscanf(words[2], "%lfx%lf", &settings.min_width_ratio, &settings.min_height_ratio);
		return give_settings(model, focused, settings);
	}
	if (strcmp(verb, "next-box") == 0) {
		struct shale_box box;
		char text[32] = "floats";
		if (shale_subspace_find_next_box(model, focused, &box)) {
			snprintf(text, sizeof(text), "%d,%d %dx%d", box.x, box.y, box.width,
				 box.height);
		}
		char want[32];
		snprintf(want, sizeof(want), "%s%s%s", words[1], words[2][0] != '\0' ? " " : "",
			 words[2]);
		return strcmp(text, want) == 0;
	}
	if (strcmp(verb, "flip") == 0) {
		return shale_node_flip(model, root,
				       words[1][0] == 'h' ? SHALE_TOP_BOTTOM : SHALE_LEFT_RIGHT);
	}
	if (strcmp(verb, "balance") == 0) {
		return shale_node_balance(
		    model, words[1][0] != 0 ? part_named(world, root, words[1]) : root);
	}
	if (strcmp(verb, "equalize") == 0) {
		return shale_node_equalize(
		    model, words[1][0] != 0 ? part_named(world, root, words[1]) : root);
	}
	if (strcmp(verb, "circulate") == 0) {
		return shale_subspace_rotate_windows(model, focused, words[1][0] == 'f');
	}
	if (subspace != NULL && strcmp(verb, "tabs") == 0) { /* "beside": of a new window */
		struct shale_subspace_settings settings = subspace->settings;
		settings.tabs = strcmp(words[1], "off") != 0;
		settings.opens_beside_tabs = strcmp(words[1], "beside") == 0;
		return give_settings(model, focused, settings);
	}
	if (strcmp(verb, "tab") == 0) {
		return shale_window_move_to_tabs(
		    model, window, other,
		    words[3][0] != '\0' ? (int)strtol(words[3], NULL, 10) : -1);
	}
	if (strcmp(verb, "row") == 0) { /* the tabs in the cell of that window */
		char text[64] = "";
		owner = shale_window_find(model, window);
		shale_id tab = shale_node_next_tab(model, owner->node, 0, true);
		for (; tab != 0; tab = shale_node_next_tab(model, owner->node, tab, true)) {
			append_part(
			    world,
			    (struct shale_node_ref){tab, owner->node, tab, SHALE_NODE_REF_WINDOW},
			    text, sizeof(text));
		}
		return strcmp(text, words[2]) == 0;
	}
	if (strcmp(verb, "swap") == 0) {
		return shale_node_swap(model, part_named(world, root, words[1]),
				       part_named(world, root, words[2]));
	}
	if (strcmp(verb, "swap-subspaces") == 0) {
		return shale_subspace_swap(model, subspace_named(model, words[1]),
					   subspace_named(model, words[2]));
	}
	if (strcmp(verb, "next-to") == 0) {
		owner = shale_window_find(model, other);
		return shale_window_move_next_to(model, window,
						 owner != NULL ? owner->node : empty);
	}
	if (strcmp(verb, "beside") == 0) {
		return shale_window_move_beside(model, window, other, direction_of(words[3]));
	}
	if (strcmp(verb, "move-toward") == 0) {
		return shale_window_move_toward(model, window, direction_of(words[2]));
	}
	if (strcmp(verb, "send") == 0 || strcmp(verb, "leave") == 0) {
		shale_id target = subspace_named(model, words[2]);
		if (target == 0) {
			target = shale_subspace_find_for(model, &model->now,
							 workspace_named(model, words[2]),
							 model->now.focus_monitor);
		}
		return verb[0] == 's' ? shale_window_move_to_subspace(model, window, target)
				      : shale_window_leave_scratchpad(model, window, target);
	}
	if (strcmp(verb, "show") == 0) {
		return shale_workspace_show(model, workspace_named(model, words[1]));
	}
	if (strcmp(verb, "go") == 0) {
		return shale_subspace_focus(model, subspace_named(model, words[1]));
	}
	if (strcmp(verb, "last") == 0) {
		const struct shale_window *focus = shale_window_find(model, model->now.focus);
		const struct shale_window *last =
		    shale_window_find_before(model, focus != NULL ? focus->focused : 0);
		return last != NULL && last->id == window;
	}
	if (strcmp(verb, "monitor") == 0) {
		return shale_monitor_focus(model, monitor_named(model, words[1]));
	}
	if (strcmp(verb, "float") == 0 || strcmp(verb, "tile") == 0 ||
	    strcmp(verb, "pseudo") == 0 || strcmp(verb, "scratchpad") == 0) {
		return shale_window_set_state(model, window, state_of(verb));
	}
	if (strcmp(verb, "fullscreen") == 0) {
		return shale_window_set_fullscreen(model, window, words[2][0] == '\0');
	}
	if (strcmp(verb, "maximize") == 0) {
		return shale_window_set_maximized(model, window, words[2][0] == '\0');
	}
	if (strcmp(verb, "snap") == 0) {
		bool snapped = strcmp(words[2], "off") != 0;
		return shale_window_set_snapped(model, window, snapped,
						snapped ? direction_of(words[2]) : SHALE_NORTH);
	}
	if (strcmp(verb, "sticky") == 0) {
		return shale_window_set_sticky(model, window, words[2][0] == '\0');
	}
	if (strcmp(verb, "parent") == 0) {
		return shale_window_set_parent(model, window, other);
	}
	if (strcmp(verb, "conceal") == 0) {
		return shale_window_set_minimized(model, window, words[2][0] == '\0');
	}
	if (strcmp(verb, "primary") == 0) {
		return shale_monitor_set_primary(model, monitor_named(model, words[1]));
	}
	if (strcmp(verb, "hide") == 0) {
		return shale_window_hide_scratchpad(model, window);
	}
	if (strcmp(verb, "monocle") == 0 || strcmp(verb, "tree") == 0 ||
	    strcmp(verb, "columns") == 0 || strcmp(verb, "canvas") == 0) {
		return shale_subspace_set_layout(model, focused,
						 verb[0] == 'm' ? SHALE_LAYOUT_MONOCLE
						 : strcmp(verb, "columns") == 0
						     ? SHALE_LAYOUT_COLUMNS
						 : verb[0] == 'c' ? SHALE_LAYOUT_CANVAS
								  : SHALE_LAYOUT_TREE,
						 NULL);
	}
	if (subspace != NULL && strcmp(verb, "new-size") == 0) { /* of windows on a canvas */
		struct shale_subspace_settings settings = subspace->settings;
		settings.canvas_width = strtod(words[1], NULL);
		settings.canvas_height = strtod(words[2], NULL);
		return give_settings(model, focused, settings);
	}
	if (subspace != NULL && strcmp(verb, "free") == 0) { /* any place on a canvas */
		struct shale_subspace_settings settings = subspace->settings;
		settings.free_placement = strcmp(words[1], "off") != 0;
		return give_settings(model, focused, settings);
	}
	if (strcmp(verb, "shift") == 0) {
		return SHALE_PUT_MOVED == shale_window_shift(model, window,
							     (int)strtol(words[2], NULL, 10),
							     (int)strtol(words[3], NULL, 10));
	}
	if (strcmp(verb, "view") == 0) {
		return shale_subspace_move_view(model, focused, (int)strtol(words[1], NULL, 10),
						(int)strtol(words[2], NULL, 10));
	}
	if (strcmp(verb, "side") == 0) {
		return shale_window_move_side(model, window, direction_of(words[2]),
					      (int)strtol(words[3], NULL, 10));
	}
	if (strcmp(verb, "drop") == 0 || strcmp(verb, "place") == 0) {
		struct shale_box box = {0};
		sscanf(words[2], "%d,%d", &box.x, &box.y);
		if (sscanf(words[3], "%dx%d", &box.width, &box.height) != 2) {
			return false;
		}
		return verb[0] == 'p' ? shale_window_place(model, window, box) == SHALE_PUT_MOVED
				      : shale_window_drop(model, window, focused, box);
	}
	if (strcmp(verb, "hover") == 0) {
		return shale_window_focus_in_place(model, window);
	}
	if (strcmp(verb, "width") == 0) {
		return shale_node_set_column_width(model, part_named(world, root, words[1]),
						   strtod(words[2], NULL));
	}
	if (subspace != NULL && strcmp(verb, "own-tree") == 0) { /* the config, for one monitor */
		struct shale_subspace_settings settings = subspace->settings;
		settings.layout = SHALE_LAYOUT_TREE;
		return give_settings(model, focused, settings);
	}
	if (subspace != NULL && (strcmp(verb, "span") == 0 || strcmp(verb, "plane") == 0)) {
		/* the whole workspace, one row or one canvas */
		shale_for_each(struct shale_subspace, other_one, &model->subspaces) {
			struct shale_subspace_settings settings = other_one->settings;
			settings.row_inset = (int)strtol(words[1], NULL, 10);
			settings.layout =
			    verb[0] == 's' ? SHALE_LAYOUT_COLUMNS : SHALE_LAYOUT_CANVAS;
			settings.spans = strcmp(words[2], "off") != 0;
			if (other_one->workspace == subspace->workspace) {
				shale_subspace_set_settings(model, other_one->id, settings);
			}
		}
		shale_model_take_settings(model);
		return true;
	}
	if (subspace != NULL && strcmp(verb, "inset") == 0) {
		struct shale_subspace_settings settings = subspace->settings;
		settings.row_inset = (int)strtol(words[1], NULL, 10);
		return give_settings(model, focused, settings);
	}
	if (strcmp(verb, "box") == 0) {
		struct shale_box box;
		if (sscanf(words[2], "%d,%d", &box.x, &box.y) != 2 ||
		    sscanf(words[3], "%dx%d", &box.width, &box.height) != 2) {
			return false;
		}
		return shale_window_set_box(model, window, box);
	}
	if (strcmp(verb, "size") == 0) {
		int width, height;
		return sscanf(words[2], "%dx%d", &width, &height) == 2 &&
		       shale_window_set_size(model, window, width, height);
	}
	if (strcmp(verb, "reload") == 0) {
		return configure(model, words[1]);
	}
	if (strcmp(verb, "unplug") == 0) {
		return shale_monitor_disconnect(model, monitor_named(model, words[1]));
	}
	if (strcmp(verb, "plug") == 0) {
		struct shale_display display = display_for(words[1]);
		if (words[2][0] != '\0') {
			display.connector = words[2];
		}
		if (words[3][0] != '\0') {
			display.box.height = display.area.height = (int)strtol(words[3], NULL, 10);
		}
		return plug(model, display, words[1]);
	}
	if (strcmp(verb, "height") == 0) { /* the user gives the monitor another scale */
		struct shale_display display = display_for(words[1]);
		display.box.height = display.area.height = (int)strtol(words[2], NULL, 10);
		const bool done = plug(model, display, words[1]);
		shale_model_take_monitors(model);
		return done;
	}
	if (strcmp(verb, "twin") == 0) {
		struct shale_display display = {
		    "twin", words[1], {3000, 0, 1000, 600}, {3000, 0, 1000, 600}, true};
		return plug(model, display, words[2]);
	}
	bool answer = false;
	if (run_place_step(world, words, &answer)) {
		return answer;
	}
	fprintf(stderr, "unknown step: %s\n", verb);
	exit(1);
}

static bool run_step(struct world *world, const char *step) {
	char words[5][16] = {{0}};
	sscanf(step, "%15s %15s %15s %15s %15s", words[0], words[1], words[2], words[3], words[4]);
	bool refused = strcmp(words[0], "refused") == 0;
	if (refused) {
		memmove(words[0], words[1], sizeof(words) - sizeof(words[0]));
	}
	return run_words(world, words) != refused;
}

static void append(char *text, size_t size, const char *part) {
	size_t length = strlen(text);
	snprintf(text + length, size - length, "%s", part);
}

static void list_windows(const struct world *world, char *text, size_t size, bool parked) {
	const char *before = parked ? "; parked " : "; hidden ";
	for (int i = 0; i < world->window_count; i++) {
		if (shale_window_find(&world->model, world->windows[i]) == NULL) {
			continue;
		}
		const struct shale_window_place *place =
		    &world->model.now.windows[shale_id_row(world->windows[i])];
		if (!place->visible && (place->monitor == 0) == parked) {
			append(text, size, before);
			append(text, size, world->names[i]);
			before = " ";
		}
	}
}

static const char *list_empty(const struct shale_model *model, shale_id root, const char *before,
			      char *text, size_t size) {
	for (int index = 1;; index++) {
		int number = index;
		shale_id id = find_empty(model, root, &number);
		if (id == 0) {
			return before;
		}
		struct shale_box box = model->now.nodes[shale_id_row(id)].box;
		char part[64];
		snprintf(part, sizeof(part), "%s%s%d,%d %dx%d", before,
			 shale_node_find(model, id)->waits ? "+" : "-", box.x, box.y, box.width,
			 box.height);
		append(text, size, part);
		before = ", ";
	}
}

static void describe(const struct world *world, char *text, size_t size) {
	const struct shale_model *model = &world->model;
	const char *before = "";
	text[0] = '\0';
	shale_for_each(struct shale_monitor, monitor, &model->monitors) {
		if (!monitor->connected) {
			continue;
		}
		const struct shale_workspace *workspace = shale_workspace_find(
		    model, model->now.monitors[shale_id_row(monitor->id)].workspace);
		append(text, size, before);
		append(text, size, monitor->key);
		append(text, size, " ");
		append(text, size, workspace != NULL ? workspace->name : "-");
		before = ": ";
		for (int i = 0; i < world->window_count; i++) {
			shale_id id = world->windows[i];
			if (shale_window_find(model, id) == NULL ||
			    !model->now.windows[shale_id_row(id)].visible ||
			    model->now.windows[shale_id_row(id)].monitor != monitor->id) {
				continue;
			}
			const struct shale_window_place *place =
			    &model->now.windows[shale_id_row(id)];
			struct shale_box box = place->box;
			char part[64];
			snprintf(part, sizeof(part), "%s%s%s%s %d,%d %dx%d", before,
				 place->covered ? "~" : "", id == model->now.focus ? "*" : "",
				 world->names[i], box.x, box.y, box.width, box.height);
			append(text, size, part);
			before = ", ";
		}
		shale_for_each(struct shale_subspace, subspace, &model->subspaces) {
			const struct shale_subspace_place *place =
			    &model->now.subspaces[shale_id_row(subspace->id)];
			if (place->visible && place->monitor == monitor->id && place->takes_space) {
				before = list_empty(model, subspace->root, before, text, size);
			}
		}
		before = "; ";
	}
	list_windows(world, text, size, false);
	list_windows(world, text, size, true);
}

static bool run_case(const struct test_case *test) {
	struct world world = {0};
	char steps[512], text[1024];
	bool passed = true;
	setup(&world.model, test->layout);
	snprintf(steps, sizeof(steps), "%s", test->steps);
	char *rest = NULL;
	for (char *step = strtok_r(steps, ";", &rest); step != NULL;
	     step = strtok_r(NULL, ";", &rest)) {
		if (!run_step(&world, step)) {
			printf("FAIL %s: unexpected answer to:%s\n", test->name, step);
			passed = false;
		}
	}
	describe(&world, text, sizeof(text));
	if (strcmp(text, test->expected) != 0) {
		printf("FAIL %s\n  steps    %s\n  expected %s\n  got      %s\n", test->name,
		       test->steps, test->expected, text);
		passed = false;
	}
	shale_model_finish(&world.model);
	return passed;
}

/* Names and identities at and over the limit, and a table that is full. */
static bool check_limits(void) {
	struct shale_model model;
	char text[SHALE_IDENTITY_SIZE + 1];
	memset(text, 'x', sizeof(text));
	text[SHALE_IDENTITY_SIZE] = '\0';
	shale_model_init(&model);
	struct shale_display display = {text, "DP-1", {0, 0, 100, 100}, {0, 0, 100, 100}, true};
	bool passed = shale_monitor_connect(&model, display) == 0;
	display.identity = text + 1;
	passed = passed && shale_monitor_connect(&model, display) != 0;
	display.identity = text + 2;
	shale_id monitor = shale_monitor_connect(&model, display);
	passed = passed && monitor != 0 && !shale_monitor_set_key(&model, monitor, NULL);
	passed = passed && !shale_monitor_set_key(&model, monitor, "any");

	const char *longest = text + SHALE_IDENTITY_SIZE - 63, *longer = longest - 1;
	const struct shale_workspace_line good = {longest, longest, {longest}, false};
	const struct shale_workspace_line wrong[][2] = {
	    {good, {longer, "1", {"a"}, false}}, {good, {"1", longer, {"a"}, false}},
	    {good, {"1", "1", {longer}, false}}, {good, {"1", "1", {NULL}, false}},
	    {good, {NULL, "1", {"a"}, false}},	 {good, good},
	};
	passed = passed && shale_model_configure(&model, &good, 1);
	passed = passed && !shale_model_configure(&model, &good, 0);
	for (size_t i = 0; i < sizeof(wrong) / sizeof(wrong[0]); i++) {
		passed = passed && !shale_model_configure(&model, wrong[i], 2);
	}
	int subspaces = 0;
	shale_for_each(struct shale_subspace, subspace, &model.subspaces) {
		subspaces++;
	}
	passed = passed && subspaces == 1;

	shale_id first = *(shale_id *)shale_table_add(&model.nodes);
	for (int i = 1; i < SHALE_ROWS_MAX; i++) {
		passed = passed && shale_table_add(&model.nodes) != NULL;
	}
	passed = passed && shale_table_add(&model.nodes) == NULL;
	shale_table_remove(&model.nodes, first);
	passed = passed && shale_table_add(&model.nodes) != NULL;
	passed = passed && shale_node_find(&model, first) == NULL;
	shale_model_finish(&model);
	if (!passed) {
		printf("FAIL limits\n");
	}
	return passed;
}

/* Where things go, and in which order: what is not in the picture of a case. */
static const struct test_case PLACE_CASES[] = {
    /* where a window goes that is sent to a monitor */
    {"to the subspace of the last used window", "desktop",
     "show 4; open a; open b 4/secondary; unplug secondary; focus b; monitor reference; target "
     "primary 4/secondary; focus a; monitor reference; target primary 4/primary",
     "primary 4: a 0,0 500x600, b 500,0 500x600; reference 4"},
    {"or to the one with the focus, also when it is empty", "desktop",
     "show 4; open a; unplug secondary; go 4/secondary; target primary 4/secondary; monitor "
     "reference; target primary 4/primary",
     "primary 4: a 0,0 1000x600; reference 4"},
    {"without a window at home before a guest", "one",
     "plug secondary; reload turned; unplug secondary; plug tv; monitor tv; target primary "
     "4/primary",
     "primary 4; tv -"},
    {"then in the order of the config", "one",
     "reload guest-first; plug tv; monitor tv; target primary 1/secondary", "primary 1; tv -"},
    {"a sticky window of another workspace does not count", "one",
     "plug tv; monitor primary; open a; sticky a; show 2; monitor tv; target primary 2/primary",
     "primary 2: a 250,120 500x360; tv -"},
    {"it is seen in the subspace that its monitor shows", "one",
     "open a; seen a 1/primary; sticky a; show 2; seen a 2/primary; show 1; seen a 1/primary",
     "primary 1: *a 250,120 500x360"},
    {"a hidden one too, and it stays there when it ends", "one",
     "open a; sticky a; conceal a; show 2; seen a 2/primary; sticky a off; show 1; seen a "
     "2/primary",
     "primary 1; hidden a"},
    {"it waits at home while its monitor is away", "one",
     "open a; sticky a; show 2; unplug primary; seen a 1/primary; plug primary; seen a 2/primary",
     "primary 2: *a 250,120 500x360"},
    {"another window is where it is, a scratchpad window nowhere", "one",
     "open a; show 2; seen a 1/primary; open s - scratchpad; seen s -", "primary 2; hidden a s"},
    {"a blank monitor has none", "one", "plug tv; target tv -; target primary 1/primary",
     "primary 1; tv -"},

    {"while the monitor is away, one that waits for it: the one that it showed last", "desktop",
     "unplug primary; unplug reference; unplug secondary; target secondary 4/secondary; target "
     "reference 4/reference; plug secondary; monitor secondary; show 6; unplug secondary; target "
     "secondary 6/secondary; target primary 1/primary",
     ""},
    {"and none when all are on another monitor", "desktop",
     "unplug secondary; target secondary -; target primary 1/primary", "primary 1; reference 4"},
    {"it is not at home there", "one",
     "reload 4b-moves; plug reference; target reference 4/reference; unplug reference; target "
     "reference 4/reference; target primary 4/primary",
     "primary 4"},
    {"while all are away, the last focused one has the focused subspace, also a guest", "desktop",
     "unplug reference; unplug secondary; show 6; open a; unplug primary; target primary "
     "6/secondary; open b; "
     "target primary 6/secondary; plug primary",
     "primary 6: a 0,0 500x600, *b 500,0 500x600"},
    {"also when it is empty", "desktop",
     "unplug reference; unplug secondary; show 6; unplug primary; target primary 6/secondary; open "
     "b; plug primary",
     "primary 6: *b 0,0 1000x600"},

    /* the monitor that a subspace goes back to */
    {"home is the first choice, also while it is away", "desktop",
     "home 4/secondary secondary; unplug secondary; home 4/secondary secondary; home 4/primary "
     "primary",
     "primary 1; reference 4"},
    {"not one that was never here", "one", "reload tv-line; home 3/tv -; plug tv; home 3/tv tv",
     "primary 1; tv 3"},
    {"for any it is where the user opened it", "any",
     "plug tv; monitor tv; home 2/any -; show 2; home 2/any tv; unplug tv; home 2/any tv",
     "primary 1"},
    {"for each it is that monitor", "one",
     "plug tv; reload only-each; home 1/tv tv; unplug tv; home 1/tv tv", "primary 1"},

    /* on the desk */
    {"monitors are in order from the left", "desktop",
     "plug tv; order tv primary secondary reference", "primary 1; secondary 4; reference 4; tv -"},
    {"also one that is away", "desktop", "unplug secondary; order primary secondary reference",
     "primary 1; reference 4"},
    {"the subspaces of a monitor: its own ones, then the guests", "one",
     "reload turned; has primary 4/primary 4/secondary", "primary 4"},
    {"guests in the order of the config", "one",
     "reload guest-first; has primary 1/secondary 1/reference", "primary 1"},
    {"those that wait for a monitor are still its own", "one",
     "reload tv-line; plug tv; has tv 3/tv; unplug tv; has tv 3/tv; has primary 1/primary "
     "2/primary",
     "primary 1"},
    {"without a home they are nowhere", "one", "reload tv-line; has - 3/tv; plug tv; has -",
     "primary 1; tv 3"},
};

/* A subspace as a row of columns. */
static const struct test_case SCROLL_CASES[] = {
    /* what opens and closes */
    {"one window has a half, at the left", "one", "columns; open a", "primary 1: *a 0,0 500x600"},
    {"a new window is a column at the right, and none gets smaller", "one",
     "columns; open a; open b; open c", "primary 1: b 0,0 500x600, *c 500,0 500x600; hidden a"},
    {"it goes beside the one with the focus", "one",
     "columns; open a; open b; open c; focus a; open d",
     "primary 1: a 0,0 500x600, *d 500,0 500x600; hidden b c"},
    {"without the focus it moves no row", "one",
     "columns; open a; open b; open c; open d; choose a; open e - - behind; parts a|e|b|c|d",
     "primary 1: c 0,0 500x600, *d 500,0 500x600; hidden a b e"},
    {"it never floats for want of room", "small",
     "columns; open a; open b; open c; open d; open e; open f",
     "primary 1: e 0,0 100x200, *f 100,0 100x200; hidden a b c d"},
    {"a dialog floats, and the row stands still", "one",
     "columns; open a; open b; open c; open d - float of-a",
     "primary 1: b 0,0 500x600, c 500,0 500x600, *d 250,120 500x360; hidden a"},
    {"the row goes back to the window that had the focus before", "one",
     "columns; open a; open b; open c; close c", "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"one closes out of view: the row stands still", "one",
     "columns; open a; open b; open c; open d; close a",
     "primary 1: c 0,0 500x600, *d 500,0 500x600; hidden b"},
    {"one closes in view: the next one comes to its place", "one",
     "columns; open a; open b; open c; open d; focus b; close b",
     "primary 1: c 0,0 500x600, *d 500,0 500x600; hidden a"},
    /* the focus */
    {"a column out of view comes in", "one", "columns; open a; open b; open c; focus a",
     "primary 1: *a 0,0 500x600, b 500,0 500x600; hidden c"},
    {"one in view moves no row", "one", "columns; open a; open b; open c; focus b",
     "primary 1: *b 0,0 500x600, c 500,0 500x600; hidden a"},
    {"the pointer moves no row", "one", "columns; open a; open b; width b 0.75; focus a; hover b",
     "primary 1: a 0,0 500x600, *b 500,0 750x600"},
    {"also on the way back", "one",
     "columns; open a; open b; width b 0.75; focus a; hover b; hover a",
     "primary 1: *a 0,0 500x600, b 500,0 750x600"},
    {"until the user means the window", "one",
     "columns; open a; open b; width b 0.75; focus a; hover b; focus b",
     "primary 1: a -250,0 500x600, *b 250,0 750x600"},
    {"also the pointer brings one that is out of view", "one",
     "columns; open a; open b; open c; hover a",
     "primary 1: *a 0,0 500x600, b 500,0 500x600; hidden c"},
    {"a window that opens comes in whole, also after the pointer", "one",
     "columns; open a; open b; width b 0.3; hover a; hover b; open c",
     "primary 1: a -300,0 500x600, b 200,0 300x600, *c 500,0 500x600"},
    /* moves */
    {"a window passes the next column", "one",
     "columns; open a; open b; open c; move-toward c west",
     "primary 1: b 500,0 500x600, *c 0,0 500x600; hidden a"},
    {"up to the end of the row, also out of view", "one",
     "columns; open a; open b; open c; move-toward b west; refused move-toward b west",
     "primary 1: a 0,0 500x600, *c 500,0 500x600; hidden b"},
    {"an edge up or down is in the column", "one",
     "columns; open a; open b; open c; beside c b south",
     "primary 1: a 0,0 500x600, b 500,0 500x300, *c 500,300 500x300"},
    {"where it goes up and down", "one",
     "columns; open a; open b; open c; beside c b south; move-toward c north",
     "primary 1: a 0,0 500x600, b 500,300 500x300, *c 500,0 500x300"},
    {"out of it to the east", "one",
     "columns; open a; open b; open c; beside c b south; move-toward c east",
     "primary 1: b 0,0 500x600, *c 500,0 500x600; hidden a"},
    {"and to the west", "one",
     "columns; open a; open b; open c; beside c b south; move-toward c west",
     "primary 1: b 500,0 500x600, *c 0,0 500x600; hidden a"},
    {"an edge at the side is a column", "one",
     "columns; open a; open b; open c; beside a c east; refused beside a c east",
     "primary 1: b 0,0 500x600, *c 500,0 500x600; hidden a"},
    {"the width goes along", "one", "columns; open a; open b; width a 0.3; move-toward a east",
     "primary 1: a 500,0 300x600, *b 0,0 500x600"},
    {"at the end it joins the next monitor", "desktop",
     "show 6; columns; monitor primary; show 1; columns; open a; move-toward a east",
     "primary 1; secondary 6: *a 1000,0 500x600; reference 4"},
    {"two change places", "one", "columns; open a; open b; open c; swap a c",
     "primary 1: b 500,0 500x600, *c 0,0 500x600; hidden a"},
    {"a preselected space at the side is the next column", "one",
     "columns; open a; open b; preselect b west 0.5; open c",
     "primary 1: b 500,0 500x600, *c 0,0 500x600; hidden a"},
    {"one below is in the column", "one", "columns; open a; open b; preselect b south 0.5; open c",
     "primary 1: a 0,0 500x600, b 500,0 500x300, *c 500,300 500x300"},
    {"an empty column waits", "one", "columns; open a; empty wait; open b; open c; parts a|b|c",
     "primary 1: b 0,0 500x600, *c 500,0 500x600; hidden a"},
    {"more of them", "one", "columns; open a; split a east 3; open b",
     "primary 1: a 0,0 500x600, *b 500,0 500x600, +1000,0 500x600"},
    /* widths */
    {"three thirds fill the subspace", "one",
     "columns; open a; open b; open c; width a 0.333333333333; width b 0.333333333333; width c "
     "0.333333333333",
     "primary 1: a 0,0 333x600, b 333,0 334x600, *c 667,0 333x600"},
    {"a ratio is the width of a column", "one", "columns; open a; open b; ratio a 0.3",
     "primary 1: a 0,0 300x600, *b 300,0 500x600"},
    {"but in a column the share of its height", "one",
     "columns; open a; open b; beside b a south; ratio b 0.3",
     "primary 1: a 0,0 500x420, *b 0,420 500x180"},
    {"an edge changes only the column before it, and the row stays", "one",
     "columns; open a; open b; resize a east 100", "primary 1: a 0,0 600x600, *b 600,0 500x600"},
    {"the edge at its other side is the same", "one",
     "columns; open a; open b; resize b west -100; refused resize a west 10",
     "primary 1: a 0,0 400x600, *b 400,0 500x600"},
    {"the last column has an edge too", "one", "columns; open a; resize a east 100",
     "primary 1: *a 0,0 600x600"},
    {"down to the minimum", "one",
     "columns; open a; open b; resize a east -1000; refused resize a east -1",
     "primary 1: a 0,0 100x600, *b 100,0 500x600"},
    {"equalize gives all the default", "one",
     "columns; open a; open b; width a 0.3; width b 0.9; equalize",
     "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"the sides stay free for the gaps", "one", "inset 10; columns; open a; open b; open c",
     "primary 1: b 10,0 490x600, *c 500,0 490x600; hidden a"},
    /* the same tree */
    {"the children of the top split are the columns", "one", "open a; open b; open c; columns",
     "primary 1: a 0,0 500x600, b 500,0 500x300, *c 500,300 500x300"},
    {"back in the tree each has its share again", "one",
     "open a; open b; open c; columns; width a 0.3; tree",
     "primary 1: a 0,0 500x600, b 500,0 500x300, *c 500,300 500x300"},
    {"and the row its widths", "one", "columns; open a; open b; width a 0.3; tree; columns",
     "primary 1: a 0,0 300x600, *b 300,0 500x600"},
    {"one that floats leaves the row", "one", "columns; open a; open b; open c; float b",
     "primary 1: a 0,0 500x600, b 250,120 500x360, *c 500,0 500x600"},
    {"and comes back to its place", "one", "columns; open a; open b; open c; float b; tile b",
     "primary 1: b 0,0 500x600, *c 500,0 500x600; hidden a"},
    {"fullscreen covers the row", "one", "columns; open a; open b; open c; fullscreen c",
     "primary 1: ~b 0,0 500x600, *c 0,0 1000x600; hidden a"},
    {"which is there after it", "one",
     "columns; open a; open b; open c; fullscreen c; fullscreen c off",
     "primary 1: b 0,0 500x600, *c 500,0 500x600; hidden a"},
    {"a window of the row can have the focus below it", "one",
     "columns; open a; open b; open c; fullscreen c; focus a",
     "primary 1: ~*a 0,0 500x600, ~b 500,0 500x600, c 0,0 1000x600"},
    {"an unplug and back change nothing", "desktop",
     "columns; open a; open b; open c; focus b; unplug primary; plug primary",
     "primary 1: *b 0,0 500x600, c 500,0 500x600; secondary 4; reference 4; hidden a"},
    {"a workspace that goes gives its columns", "one",
     "columns; open a; open b; show 2; columns; open c; open d; show 1; reload first; parts "
     "a|b|c|d",
     "primary 1: a 0,0 500x600, *b 500,0 500x600; hidden c d"},
};

/* A subspace as a part of a plane without an end. Its view is 1000x600. */
static const struct test_case SPAN_CASES[] = {
    {"a row goes on over the next monitor", "pair", "show 4; span; open a; open b; open c; open d",
     "primary 4: a 0,0 500x600, b 500,0 500x600; secondary 4: c 1000,0 500x600, *d 1500,0 500x600"},
    {"both views move together", "pair", "show 4; span; open a; open b; open c; open d; open e",
     "primary 4: b 0,0 500x600, c 500,0 500x600; secondary 4: d 1000,0 500x600, *e 1500,0 500x600; "
     "hidden a"},
    {"and back to the first one", "pair",
     "show 4; span; open a; open b; open c; open d; open e; focus a",
     "primary 4: *a 0,0 500x600, b 500,0 500x600; secondary 4: c 1000,0 500x600, d 1500,0 500x600; "
     "hidden e"},
    {"a new window is beside the focus, and not on the empty monitor", "pair",
     "show 4; span; open a", "primary 4: *a 0,0 500x600; secondary 4"},
    {"also when its windows are of both trees", "pair",
     "show 4; open a; go 4/secondary; open b; span; focus a; open c",
     "primary 4: a 0,0 500x600, *c 500,0 500x600; secondary 4: b 1000,0 500x600"},
    {"a column can lie over both monitors", "pair",
     "show 4; span; open a; open b; width a 0.7; open c",
     "primary 4: a 0,0 700x600, b 700,0 500x600; secondary 4: *c 1200,0 500x600"},
    {"with half of it on each one it is on the left one", "pair",
     "show 4; span; open a; open b; width a 0.75; open c",
     "primary 4: a 0,0 750x600, b 750,0 500x600; secondary 4: *c 1250,0 500x600"},
    {"but the one with the focus is whole on one", "pair",
     "show 4; span; open a; open b; width a 0.7; open c; focus b",
     "primary 4: a -200,0 700x600, *b 500,0 500x600; secondary 4: c 1000,0 500x600"},
    {"the other monitor shows something else, and this one stays as it is", "pair",
     "show 4; span; open a; open b; open c; open d; open e; focus c; show 6",
     "primary 4: b 0,0 500x600, c 500,0 500x600; secondary 6; hidden a d e"},
    {"also when the focus was on the one that goes", "pair",
     "show 4; span; open a; open b; open c; open d; open e; show 6",
     "primary 4: b 0,0 500x600, c 500,0 500x600; secondary 6; hidden a d e"},
    {"and when it comes back", "pair",
     "show 4; span; open a; open b; open c; open d; open e; show 6; go 4/secondary",
     "primary 4: b 0,0 500x600, c 500,0 500x600; secondary 4: d 1000,0 500x600, *e 1500,0 500x600; "
     "hidden a"},
    {"the focus still reaches the columns behind", "pair",
     "show 4; span; open a; open b; open c; open d; open e; show 6; focus d",
     "primary 4: c 0,0 500x600, *d 500,0 500x600; secondary 6; hidden a b e"},
    {"the first monitor goes, and the second one stays as it is", "pair",
     "show 4; span; open a; open b; open c; open d; show 1",
     "primary 1; secondary 4: c 1000,0 500x600, d 1500,0 500x600; hidden a b"},
    {"unplug", "pair", "show 4; span; open a; open b; open c; open d; open e; unplug secondary",
     "primary 4: b 0,0 500x600, *c 500,0 500x600; hidden a d e"},
    {"and replug", "pair",
     "show 4; span; open a; open b; open c; open d; open e; unplug secondary; plug secondary",
     "primary 4: b 0,0 500x600, c 500,0 500x600; secondary 4: d 1000,0 500x600, *e 1500,0 500x600; "
     "hidden a"},
    {"another height at the replug breaks it, with a column over the bezel", "pair",
     "show 4; span; open a; open b; width b 0.7; focus a; unplug secondary; plug secondary DP-2 "
     "500",
     "primary 4: *a 0,0 500x600, b 500,0 700x600; secondary 4"},
    {"and the old height joins it again", "pair",
     "show 4; span; open a; open b; width b 0.7; focus a; unplug secondary; plug secondary DP-2 "
     "500; "
     "unplug secondary; plug secondary DP-2 600; open c",
     "primary 4: a 0,0 500x600, *c 500,0 500x600; secondary 4: b 1000,0 700x600"},
    {"a new gap leaves the row at its place", "pair",
     "show 4; span; open a; open b; open c; width a 0.7; width b 0.7; width c 0.7; focus a; focus "
     "b; "
     "span 7; span",
     "primary 4: a 300,0 700x600; secondary 4: *b 1000,0 700x600, c 1700,0 700x600"},
    {"a width is a share of the narrowest monitor", "wide", "show 4; span; open a; open b; open c",
     "primary 4: a -200,0 400x600, b 200,0 400x600, *c 600,0 400x600; narrow 4"},
    {"each monitor has its gap", "pair", "show 4; span 10; open a; open b; open c",
     "primary 4: a 10,0 490x600, b 500,0 490x600; secondary 4: *c 1010,0 490x600"},
    {"fullscreen stays on its monitor while the row moves on", "pair",
     "show 4; span; open a; open b; open c; open d; fullscreen d; focus a; open e",
     "primary 4: a 0,0 500x600, *e 500,0 500x600; secondary 4: ~b 1000,0 500x600, ~c 1500,0 "
     "500x600, d 1000,0 1000x600"},
    {"a window that leaves fullscreen comes back where it was, not below another one", "pair",
     "show 4; span; open c; width c 1; open n; width n 1; open f; width f 1; fullscreen "
     "f; focus n; fullscreen n; focus c; focus n; fullscreen n off",
     "primary 4: *n 0,0 1000x600; secondary 4: f 1000,0 1000x600; hidden c"},
    {"also with another mode", "pair",
     "show 4; span; open c; width c 1; open n; width n 1; open f; width f 1; fullscreen "
     "f; focus n; fullscreen n; focus c; focus n; pseudo n",
     "primary 4: *n 0,0 1000x600; secondary 4: f 1000,0 1000x600; hidden c"},
    {"without the focus it moves nothing", "pair",
     "show 4; span; open c; width c 1; open n; width n 1; open f; width f 1; fullscreen "
     "f; focus n; fullscreen n; focus c; focus n; focus c; fullscreen n off",
     "primary 4: *c 0,0 1000x600; secondary 4: ~n 1000,0 1000x600, f 1000,0 1000x600"},
    {"nor when nothing is in front of it", "pair",
     "show 4; span; open c; width c 1; open n; width n 1; open f; width f 1; focus n; "
     "fullscreen n; focus c; focus n; fullscreen n off",
     "primary 4: c 0,0 1000x600; secondary 4: *n 1000,0 1000x600; hidden f"},
    {"at the end of the row it cannot, and the one in front gets the focus", "pair",
     "show 4; span; open n; width n 1; open c; width c 1; open f 4/secondary; float f; "
     "fullscreen f; focus n; fullscreen n; focus c; move-toward c west; focus n; "
     "fullscreen n off",
     "primary 4: c 0,0 1000x600; secondary 4: ~n 1000,0 1000x600, *f 1000,0 1000x600"},
    {"nor when both were fullscreen on one monitor", "pair",
     "show 4; span; open a; open b; fullscreen a; fullscreen b; fullscreen b off",
     "primary 4: *a 0,0 1000x600, ~b 500,0 500x600; secondary 4"},
    {"the focus goes to a monitor, and its window does not go below a fullscreen one", "pair",
     "show 4; span; open a; width a 1; open b; width b 0.7; open c; width c 0.7; fullscreen c; "
     "monitor primary",
     "primary 4: a -400,0 1000x600, *b 600,0 700x600; secondary 4: c 1000,0 1000x600"},
    {"a canvas that had half of its monitor is back at the same pixel", "pair",
     "show 4; canvas; open s 4/secondary; open a; open b; open c; width c 0.671; unplug secondary; "
     "focus c; plug secondary",
     "primary 4: b -171,0 500x600, *c 329,0 671x600; secondary 4: s 1000,0 1000x600; hidden a"},
    {"also when another monitor is in the place of its own", "other",
     "show 4; unplug reference; span; open a; open b; open c; open d; fullscreen c; unplug "
     "secondary; plug reference DP-3 600; focus a; width a 1; width b 1",
     "primary 4: ~*a 0,0 500x600, ~b 500,0 500x600, c 0,0 1000x600; reference 4: d 2250,0 "
     "250x600"},
    {"a window floats where it was", "pair",
     "show 4; span; open a; open b; open c; open d; float c",
     "primary 4: a 0,0 500x600, b 500,0 500x600; secondary 4: c 1250,120 500x360, *d 1000,0 "
     "500x600"},
    {"a row goes on behind a monitor that shows something else", "row3",
     "show 4; span; open a; open b; open c; open d; open e; open f; show 8",
     "primary 8; secondary 4: e 1000,0 500x600, f 1500,0 500x600; laptop 4: "
     "c -1000,0 500x600, d -500,0 500x600; hidden a b"},
    {"a monitor with another height is not joined", "other",
     "show 4; span; open a; open b; go 4/reference; open c",
     "primary 4: a 0,0 500x600, b 500,0 500x600; secondary 4; reference 4: *c 2000,0 250x400"},
    {"nor does it change the widths of the row that goes there", "other",
     "show 4; span; open a; open b; open c; unplug secondary",
     "primary 4: a 0,0 500x600, *b 500,0 500x600; reference 4; hidden c"},
    {"nor one with another layout", "pair",
     "show 4; span; open a; open b; open c; go 4/secondary; own-tree; go 4/secondary; open d",
     "primary 4: b 0,0 500x600, c 500,0 500x600; secondary 4: *d 1000,0 1000x600; hidden a"},
    {"a move to the next monitor is beside what it shows", "pair",
     "show 4; span; open a; open b; open c; focus a; send a 4/secondary",
     "primary 4: b 0,0 500x600, c 500,0 500x600; secondary 4: *a 1000,0 500x600"},
    {"a direction goes along the row", "pair",
     "show 4; span; open a; open b; open c; open d; toward b east c; toward c west b; "
     "toward d east -; toward a west -",
     "primary 4: a 0,0 500x600, b 500,0 500x600; secondary 4: c 1000,0 500x600, *d 1500,0 500x600"},
    {"also where no monitor shows it, and at the end to the next monitor", "pair",
     "show 4; span; open a; open b; open c; open d; show 6; open e; toward b east c; "
     "toward c east d; toward d east e",
     "primary 4: a 0,0 500x600, b 500,0 500x600; secondary 6: *e 1000,0 1000x600; hidden c d"},
    {"it is on that monitor already", "pair",
     "show 4; span; open a; open b; open c; open d; refused send c 4/secondary; refused send b "
     "4/primary",
     "primary 4: a 0,0 500x600, b 500,0 500x600; secondary 4: c 1000,0 500x600, *d 1500,0 500x600"},
    {"a window opens beside the focus, also on the next monitor", "pair",
     "show 4; span; open a; open b; open c; open d; monitor primary; open e",
     "primary 4: a 0,0 500x600, b 500,0 500x600; secondary 4: c 1500,0 500x600, *e 1000,0 500x600; "
     "hidden d"},
    {"and goes back into the row where it floats", "pair",
     "show 4; span; open a; open b; open c; open d; float c; focus a; tile c",
     "primary 4: *a 0,0 500x600, b 500,0 500x600; secondary 4: c 1500,0 500x600, d 1000,0 500x600"},
    {"a sticky one stays on its monitor", "pair",
     "show 4; span; open a; open b; open c; open d; sticky c; show 6",
     "primary 4: a 0,0 500x600, b 500,0 500x600; secondary 6: *c 1250,120 500x360; hidden d"},
    {"windows of two trees change places", "pair",
     "show 4; open a; go 4/secondary; open b; span; swap a b",
     "primary 4: a 500,0 500x600, *b 0,0 500x600; secondary 4"},
    {"the last one closes, and no gap is at the end", "pair",
     "show 4; span; open a; open b; open c; open d; open e; close e",
     "primary 4: a 0,0 500x600, b 500,0 500x600; secondary 4: c 1000,0 500x600, *d 1500,0 500x600"},
    {"all monitors go and come back", "pair",
     "show 4; span; open a; open b; open c; open d; open e; unplug secondary; unplug primary; "
     "plug secondary; plug primary",
     "primary 4: b 0,0 500x600, c 500,0 500x600; secondary 4: d 1000,0 500x600, *e 1500,0 500x600; "
     "hidden a"},
    {"a window that is out of view has the nearest monitor", "pair",
     "show 4; span; open a; open b; open c; open d; open e; fullscreen a",
     "primary 4: a 0,0 1000x600, ~b 0,0 500x600, ~c 500,0 500x600; secondary 4: d 1000,0 500x600, "
     "*e 1500,0 500x600"},
    {"a pseudo-tiled window is out of view before its column is", "pair",
     "show 4; span; open a; float a; box a 0,0 200x200; pseudo a; open b; width b 0.7; open c; "
     "width c 0.7; open d",
     "primary 4: b 100,0 700x600; secondary 4: c 800,0 700x600, *d 1500,0 500x600; hidden a"},
    {"a column moves along the row over both", "pair",
     "show 4; span; open a; open b; open c; focus b; move-toward b east",
     "primary 4: a 0,0 500x600, c 500,0 500x600; secondary 4: *b 1000,0 500x600"},
};

/* On "pair" primary is at 0 to 1000 and secondary at 1000 to 2000. */
static const struct test_case PLANE_CASES[] = {
    {"windows go on at the next monitor", "pair", "show 4; plane; open a; open b; open c; open d",
     "primary 4: a 0,0 500x600, b 500,0 500x600; secondary 4: c 1000,0 500x600, *d 1500,0 500x600"},
    {"then the plane moves, on all monitors at once", "pair",
     "show 4; plane; open a; open b; open c; open d; open e",
     "primary 4: b 0,0 500x600, c 500,0 500x600; secondary 4: d 1000,0 500x600, *e 1500,0 500x600; "
     "hidden a"},
    {"and back to the first one", "pair",
     "show 4; plane; open a; open b; open c; open d; open e; focus a",
     "primary 4: *a 0,0 500x600, b 500,0 500x600; secondary 4: c 1000,0 500x600, d 1500,0 500x600; "
     "hidden e"},
    {"also down", "pair",
     "show 4; plane; open a; open b; open c; open d; move-toward d south; move-toward d south",
     "primary 4; secondary 4: *d 1500,0 500x600; hidden a b c"},
    {"the bezel takes no space, and each monitor has its gap", "pair",
     "show 4; plane 10; open a; open b; open c; open d",
     "primary 4: a 10,10 490x580, b 500,10 490x580; secondary 4: c 1010,10 490x580, *d 1500,10 "
     "490x580"},
    {"a window can lie over both", "pair", "show 4; plane; open a; open b; open c; view -250 0",
     "primary 4: a 250,0 500x600, b 750,0 500x600; secondary 4: *c 1250,0 500x600"},
    {"but the one with the focus is whole on one", "pair",
     "show 4; plane; open a; open b; open c; view -250 0; focus a; focus b",
     "primary 4: a 0,0 500x600, *b 500,0 500x600; secondary 4: c 1000,0 500x600"},
    {"a new one opens in view on its monitor first", "pair",
     "show 4; new-size 0.5 0.5; go 4/secondary; new-size 0.5 0.5; plane; open a; open b; open c",
     "primary 4; secondary 4: a 1000,0 500x300, b 1500,0 500x300, *c 1500,300 500x300"},
    {"nobody sees a pseudo-tiled window when only a strip of its cell is in view", "pair",
     "show 4; plane; open a; float a; box a 0,0 200x200; pseudo a; view 400 0",
     "primary 4; secondary 4; hidden a"},
    {"a window from another monitor goes to the one that shows no window", "desktop",
     "show 4; plane; go 4/secondary; open a; view 500 0; go 4/reference; open b; open c - tile "
     "spread",
     "primary 4: a 500,0 500x600; secondary 4: c 1000,0 500x600; reference 4: *b 2000,0 250x400"},
    {"a size is a share of the narrowest monitor", "wide", "show 4; plane; open a; open b; open c",
     "primary 4: a -200,0 400x600, b 200,0 400x600, *c 600,0 400x600; narrow 4"},
    {"the other monitor shows something else, and this one stays as it is", "pair",
     "show 4; plane; open a; open b; open c; open d; view 250 0; show 6",
     "primary 4: a -250,0 500x600, b 250,0 500x600, c 750,0 500x600; secondary 6; hidden d"},
    {"and when it comes back", "pair",
     "show 4; plane; open a; open b; open c; open d; view 250 0; show 6; go 4/secondary",
     "primary 4: a -250,0 500x600, b 250,0 500x600, c 750,0 500x600; secondary 4: *d 1250,0 "
     "500x600"},
    {"the focus still reaches the windows behind", "pair",
     "show 4; plane; open a; open b; open c; open d; show 6; focus d",
     "primary 4: c 0,0 500x600, *d 500,0 500x600; secondary 6; hidden a b"},
    {"the first monitor goes, and the second one stays as it is", "pair",
     "show 4; plane; open a; open b; open c; open d; show 1",
     "primary 1; secondary 4: c 1000,0 500x600, d 1500,0 500x600; hidden a b"},
    {"unplug", "pair", "show 4; plane; open a; open b; open c; open d; unplug secondary",
     "primary 4: a 0,0 500x600, *b 500,0 500x600; hidden c d"},
    {"and replug", "pair",
     "show 4; plane; open a; open b; open c; open d; view 0 100; unplug secondary; plug secondary",
     "primary 4: a 0,-100 500x600, b 500,-100 500x600; secondary 4: c 1000,-100 500x600, *d "
     "1500,-100 500x600"},
    {"all monitors go and come back", "pair",
     "show 4; plane; open a; open b; open c; open d; view 0 100; unplug secondary; unplug primary; "
     "plug secondary; plug primary",
     "primary 4: a 0,-100 500x600, b 500,-100 500x600; secondary 4: c 1000,-100 500x600, *d "
     "1500,-100 500x600"},
    {"a command while no monitor is here, and one line names no monitor that ever was", "pair",
     "show 4; reload pair-any; plane; open a; open b; open c; open d; unplug secondary; focus d; "
     "unplug primary; close b; plug primary",
     "primary 4: c 0,0 500x600, *d 500,0 500x600; hidden a"},
    {"the same, and both monitors are back", "pair",
     "show 4; reload pair-any; plane; open a; open b; open c; open d; unplug secondary; focus d; "
     "unplug primary; close b; plug primary; plug secondary",
     "primary 4: a 0,0 500x600; secondary 4: c 1000,0 500x600, *d 1500,0 500x600"},
    {"the same with a fullscreen window", "pair",
     "show 4; reload pair-any; plane; open a; open b; open c; open d; fullscreen d; unplug "
     "secondary; unplug primary; close b; plug primary",
     "primary 4: ~a 0,0 500x600, *d 0,0 1000x600; hidden c"},
    {"the same with a maximized window", "pair",
     "show 4; reload pair-any; plane; open a; open b; open c; open d; maximize d; unplug "
     "secondary; unplug primary; close b; plug primary",
     "primary 4: *d 0,0 1000x600; hidden a c"},
    {"no line names a monitor that ever was", "pair",
     "show 4; reload both-any; plane; open a; open b; focus a; open c; unplug primary; unplug "
     "secondary; close b; plug primary; plug secondary",
     "primary 4: *c 0,0 500x600; secondary -; hidden a"},
    {"the same in a row that was a canvas", "pair",
     "show 4; reload both-any; plane; open a; open b; focus a; open c; span; unplug primary; "
     "unplug secondary; close b; plug primary; plug secondary",
     "primary 4: a 0,0 500x300, *c 0,300 500x300; secondary -"},
    {"without a command in that time no window moves", "pair",
     "show 4; reload pair-any; plane; open a; open b; open c; open d; unplug secondary; "
     "unplug primary; plug primary; plug secondary",
     "primary 4: a 0,0 500x600, b 500,0 500x600; secondary 4: c 1000,0 500x600, *d 1500,0 "
     "500x600"},
    {"a third monitor of another height is here in that time", "pair",
     "show 4; reload pair-any; plug reference; plane; open a; open b; open c; open d; unplug "
     "secondary; unplug primary; close b; plug primary",
     "primary 4: c 0,0 500x600, *d 500,0 500x600; reference -; hidden a"},
    {"on the third monitor both halves are in reach", "pair",
     "show 4; reload pair-any; plug reference; plane; open a; open b; open c; open d; unplug "
     "secondary; unplug primary; close b; focus c",
     "reference 4: *c 2000,0 250x400, d 2250,0 250x400; hidden a"},
    {"a floating window goes to a monitor that shows the canvas", "pair",
     "show 4; reload pair-any; plane; open a; open b; open c; open d; float d; unplug secondary; "
     "focus a; focus d",
     "primary 4: a 0,0 500x600, b 500,0 500x600, *d 250,120 500x360; hidden c"},
    {"a floating window comes back with its monitor", "pair",
     "show 4; reload pair-any; plane; open a; open b; open c; open d; float d; unplug secondary; "
     "focus a; focus d; plug secondary",
     "primary 4: a 0,0 500x600, b 500,0 500x600; secondary 4: c 1000,0 500x600, *d 1250,120 "
     "500x360"},
    {"a floating window goes to a monitor that shows the row", "pair",
     "show 4; reload pair-any; span; open a; open b; open c; open d; float d; unplug secondary; "
     "focus a; focus d",
     "primary 4: a 0,0 500x600, b 500,0 500x600, *d 250,120 500x360; hidden c"},
    {"all windows were on the monitor that goes", "pair",
     "show 4; plane; open a; open b; view -1000 0; unplug secondary",
     "primary 4: a 0,0 500x600, *b 500,0 500x600"},
    {"another height at the replug makes two canvases", "pair",
     "show 4; plane; open a; open b; open c; unplug secondary; plug secondary DP-2 500; open d",
     "primary 4: a 0,0 500x600, b 500,0 500x600; secondary 4: c 1000,0 500x500, *d 1500,0 500x500"},
    {"and the old height joins them again", "pair",
     "show 4; plane; open a; open b; open c; unplug secondary; plug secondary DP-2 500; open d; "
     "unplug secondary; plug secondary DP-2 600; open e",
     "primary 4: b 0,0 500x600, c 500,0 500x600; secondary 4: d 1000,0 500x600, *e 1500,0 500x600; "
     "hidden a"},
    {"the user makes the heights the same again, and the canvases join at once", "pair",
     "show 4; plane; open a; open b; open c; height secondary 500; open d; height secondary 600",
     "primary 4: a 0,0 500x600, b 500,0 500x600; secondary 4: c 1000,0 500x600, *d 1500,0 500x600"},
    {"and nothing moves later", "pair",
     "show 4; plane; open a; open b; open c; height secondary 500; open d; height secondary 600; "
     "focus a; focus d",
     "primary 4: a 0,0 500x600, b 500,0 500x600; secondary 4: c 1000,0 500x600, *d 1500,0 500x600"},
    {"a window that was out of view is on the other monitor then", "pair",
     "show 4; plane; open a; open b; height secondary 500; open c; focus a; "
     "height secondary 600",
     "primary 4: *a 0,0 500x600, b 500,0 500x600; secondary 4: c 1000,0 500x600"},
    {"another height and back moves nothing", "pair",
     "show 4; plane; open a; open b; open c; view -250 100; height secondary 500; "
     "height secondary 600",
     "primary 4: a 250,-100 500x600, b 750,-100 500x600; secondary 4: *c 1250,-100 500x600"},
    {"from the trees each window stays where it is", "pair",
     "show 4; open a; open b; go 4/secondary; open c; open d; plane",
     "primary 4: a 0,0 500x600, b 500,0 500x600; secondary 4: c 1000,0 500x600, *d 1500,0 500x600"},
    {"also from a row over both", "pair",
     "show 4; span; open a; open b; width b 0.7; open c; plane",
     "primary 4: a 0,0 500x600, b 500,0 700x600; secondary 4: *c 1200,0 500x600"},
    {"two canvases become one, and each monitor shows what it did", "pair",
     "show 4; plane 0 off; open a; view -100 0; go 4/secondary; open b; view 0 -200; plane",
     "primary 4: a 100,0 500x600; secondary 4: *b 1000,200 500x600"},
    {"one in the way goes to the next free place", "pair",
     "show 4; plane 0 off; open a; open b; open c; go 4/secondary; open d; go 4/primary; "
     "focus a; plane",
     "primary 4: *a 0,0 500x600, b 500,0 500x600; secondary 4: c 1000,0 500x600, d 1500,0 500x600"},
    {"another layout and back", "pair",
     "show 4; plane; open a; open b; open c; view -250 100; tree; canvas",
     "primary 4: a 250,-100 500x600, b 750,-100 500x600; secondary 4: *c 1250,-100 500x600"},
    {"in the tiles each one is on the monitor where the user put it", "pair",
     "show 4; plane; open a; open b; open c; open d; tree",
     "primary 4: a 0,0 500x600, b 500,0 500x600; secondary 4: c 1000,0 500x600, *d 1500,0 500x600"},
    {"a move to the next monitor", "pair", "show 4; plane; open a; open b; send a 4/secondary",
     "primary 4: *b 500,0 500x600; secondary 4: a 1000,0 500x600"},
    {"it is on that monitor already", "pair",
     "show 4; plane; open a; open b; open c; refused send c 4/secondary; refused send b 4/primary",
     "primary 4: a 0,0 500x600, b 500,0 500x600; secondary 4: *c 1000,0 500x600"},
    {"a direction goes over the bezel", "pair",
     "show 4; plane; open a; open b; open c; open d; toward b east c; toward c west b; "
     "toward d east -; toward a west -",
     "primary 4: a 0,0 500x600, b 500,0 500x600; secondary 4: c 1000,0 500x600, *d 1500,0 500x600"},
    {"a window moves over the bezel", "pair",
     "show 4; plane; open a; open b; move-toward b east; tree",
     "primary 4: a 0,0 1000x600; secondary 4: *b 1000,0 1000x600"},
    {"a drag to the other monitor", "pair",
     "show 4; plane; open a; open b; go 4/secondary; drop a 1300,0 500x600; tree",
     "primary 4: b 0,0 1000x600; secondary 4: *a 1000,0 1000x600"},
    {"also when no window is there to touch", "pair",
     "show 4; plane; open a; open b; go 4/secondary; drop b 1400,0 500x600; tree",
     "primary 4: a 0,0 1000x600; secondary 4: *b 1000,0 1000x600"},
    {"and it lies at the corner then", "pair",
     "show 4; plane; open a; open b; go 4/secondary; drop b 1400,0 500x600",
     "primary 4: a 0,0 500x600; secondary 4: *b 1000,0 500x600"},
    {"the view goes, and the nearest window on the same monitor gets the focus", "pair",
     "show 4; plane; open a; open b; open c; open d; focus a; view 600 0",
     "primary 4: b -100,0 500x600, *c 400,0 500x600; secondary 4: d 900,0 500x600; hidden a"},
    {"no window is left there, and the focus does not jump", "pair",
     "show 4; plane; open a; width a 1; open b; move-toward b south; focus a; view 0 650",
     "primary 4; secondary 4: b 1000,-50 500x600; hidden a"},
    {"it comes back with the view", "pair",
     "show 4; plane; open a; width a 1; open b; move-toward b south; focus a; view 0 650; "
     "view 0 -650",
     "primary 4: *a 0,0 1000x600; secondary 4; hidden b"},
    {"and a new window opens where the user is", "pair",
     "show 4; plane; open a; width a 1; open b; move-toward b south; focus a; view 0 650; open c",
     "primary 4: *c 0,0 500x600; secondary 4: b 1000,-50 500x600; hidden a"},
    {"fullscreen covers its monitor, and the plane moves on the other one", "pair",
     "show 4; plane; open a; open b; open c; open d; fullscreen d; focus a; view 250 0",
     "primary 4: *a -250,0 500x600, b 250,0 500x600, c 750,0 500x600; secondary 4: d 1000,0 "
     "1000x600"},
    {"and it comes back from fullscreen where it was, not below another one", "pair",
     "show 4; plane; open c; width c 1; open n; width n 1; open f; width f 1; fullscreen"
     " f; focus n; fullscreen n; focus c; focus n; fullscreen n off",
     "primary 4: *n 0,0 1000x600; secondary 4: f 1000,0 1000x600; hidden c"},
    {"a window floats where it was", "pair",
     "show 4; plane; open a; open b; open c; open d; float c",
     "primary 4: a 0,0 500x600, b 500,0 500x600; secondary 4: c 1250,120 500x360, *d 1500,0 "
     "500x600"},
    {"and comes back to its place", "pair",
     "show 4; plane; open a; open b; open c; open d; float c; tile c",
     "primary 4: a 0,0 500x600, b 500,0 500x600; secondary 4: c 1000,0 500x600, *d 1500,0 500x600"},
    {"behind a monitor that shows something else", "row3",
     "show 4; plane; open a; open b; open c; open d; open e; open f; show 8",
     "primary 8; secondary 4: e 1000,0 500x600, f 1500,0 500x600; laptop 4: c -1000,0 500x600, d "
     "-500,0 500x600; hidden a b"},
    {"a monitor with another height is not joined", "other",
     "show 4; plane; open a; open b; go 4/reference; open c",
     "primary 4: a 0,0 500x600, b 500,0 500x600; secondary 4; reference 4: *c 2000,0 250x400"},
    {"nor one with another layout", "pair",
     "show 4; plane; open a; open b; open c; go 4/secondary; own-tree; go 4/secondary; open d",
     "primary 4: a 0,0 500x600, b 500,0 500x600; secondary 4: c 1000,0 500x600, *d 1500,0 500x600"},
    {"which comes back beside what the others put there", "pair",
     "show 4; plane; open a; open b; open c; go 4/secondary; own-tree; focus b; open d; "
     "view -250 0; plane",
     "primary 4: a -250,0 500x600, b 250,0 500x600, *d 750,0 500x600; secondary 4: c 1250,0 "
     "500x600"},
    {"a swap of the two would change nothing", "pair",
     "show 4; plane; open a; open b; open c; refused swap-subspaces 4/primary 4/secondary",
     "primary 4: a 0,0 500x600, b 500,0 500x600; secondary 4: *c 1000,0 500x600"},
    {"nor in a row when only one has columns", "pair",
     "show 4; span; open a; open b; open c; refused swap-subspaces 4/primary 4/secondary",
     "primary 4: a 0,0 500x600, b 500,0 500x600; secondary 4: *c 1000,0 500x600"},
    {"but what floats goes to the other monitor", "pair",
     "show 4; plane; open a; open b - float; swap-subspaces 4/primary 4/secondary",
     "primary 4: a 0,0 500x600; secondary 4: *b 1250,120 500x360"},
};

static const struct test_case CANVAS_CASES[] = {
    /* what opens and closes */
    {"the first window is at the upper left", "one", "canvas; open a", "primary 1: *a 0,0 500x600"},
    {"the next one is at its right", "one", "canvas; open a; open b",
     "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"nothing moves for the third one but the view", "one", "canvas; open a; open b; open c",
     "primary 1: b 0,0 500x600, *c 500,0 500x600; hidden a"},
    {"a free side in view comes first: below", "one",
     "new-size 0.5 0.5; canvas; open a; open b; open c",
     "primary 1: a 0,0 500x300, b 500,0 500x300, *c 500,300 500x300"},
    {"then the left side", "one", "new-size 0.5 0.5; canvas; open a; open b; open c; open d",
     "primary 1: a 0,0 500x300, b 500,0 500x300, c 500,300 500x300, *d 0,300 500x300"},
    {"and then one out of view", "one",
     "new-size 0.5 0.5; canvas; open a; open b; open c; open d; open e",
     "primary 1: c 500,0 500x300, d 0,0 500x300, *e 0,300 500x300; hidden a b"},
    {"with four neighbours it goes along the line", "one",
     "new-size 0.5 0.5; canvas; open a; open b; focus a; open c; focus a; open d; focus a; open e; "
     "focus a; open f",
     "primary 1: b 0,300 500x300, *f 500,300 500x300; hidden a c d e"},
    {"without the focus it moves nothing", "one", "canvas; open a; open b; open c - - behind",
     "primary 1: a 0,0 500x600, *b 500,0 500x600; hidden c"},
    {"it never floats for want of room", "small", "canvas; open a; open b; open c; open d",
     "primary 1: c 0,0 100x200, *d 100,0 100x200; hidden a b"},
    {"a closed one leaves a hole", "one",
     "canvas; open a; open b; open c; focus a; close b; view 300 0",
     "primary 1: *a -300,0 500x600, c 700,0 500x600"},
    {"which the next one takes", "one",
     "canvas; open a; open b; open c; focus a; close b; open d; view 500 0",
     "primary 1: c 500,0 500x600, *d 0,0 500x600; hidden a"},
    {"a dialog floats, and the view stands still", "one",
     "canvas; open a; open b; open c; open d - float of-a",
     "primary 1: b 0,0 500x600, c 500,0 500x600, *d 250,120 500x360; hidden a"},
    /* the focus and the view */
    {"one out of view comes in", "one", "canvas; open a; open b; open c; focus a",
     "primary 1: *a 0,0 500x600, b 500,0 500x600; hidden c"},
    {"on both axes", "one", "canvas; open a; open b; drop b 0,600 500x600; focus a; focus b",
     "primary 1: *b 0,0 500x600; hidden a"},
    {"the pointer moves no view", "one",
     "canvas; open a; open b; open c; view -250 0; hover a; hover b",
     "primary 1: a -250,0 500x600, *b 250,0 500x600, c 750,0 500x600"},
    {"until the user means the window", "one",
     "canvas; open a; open b; open c; view -250 0; hover a; focus a",
     "primary 1: *a 0,0 500x600, b 500,0 500x600; hidden c"},
    {"the one with the focus below a fullscreen one stays where it is", "one",
     "canvas; open a; open b; open c; fullscreen a; focus c; focus b; focus b",
     "primary 1: a 0,0 1000x600, ~*b 0,0 500x600, ~c 500,0 500x600"},
    {"the view goes any way and stays there", "one", "canvas; open a; open b; view 100 200",
     "primary 1: a -100,-200 500x600, *b 400,-200 500x600"},
    {"the window nearest to the middle gets the focus", "one",
     "canvas; open a; open b; open c; open d; view -900 0",
     "primary 1: a -100,0 500x600, *b 400,0 500x600, c 900,0 500x600; hidden d"},
    {"the one with the focus keeps it while it is in view", "one",
     "canvas; open a; open b; open c; view -400 0",
     "primary 1: a -100,0 500x600, b 400,0 500x600, *c 900,0 500x600"},
    {"without a window in view none has the focus", "one",
     "canvas; open a; open b; move-toward b south; move-toward b south; move-toward b south; focus "
     "a; view 0 700",
     "primary 1; hidden a b"},
    {"until one is in view again", "one",
     "canvas; open a; open b; move-toward b south; move-toward b south; move-toward b south; focus "
     "a; view 0 700; view 0 -400",
     "primary 1: *a 0,-300 500x600; hidden b"},
    {"or the user means one", "one",
     "canvas; open a; open b; move-toward b south; move-toward b south; move-toward b south; focus "
     "a; view 0 700; focus a",
     "primary 1: *a 0,0 500x600; hidden b"},
    {"the view stops where the last window would leave it", "one",
     "canvas; open a; view 5000 5000; refused view 10 10", "primary 1: *a -450,-570 500x600"},
    {"a new window opens where the user looks", "one",
     "canvas; open a; open b; move-toward b south; move-toward b south; move-toward b south; focus "
     "a; view 0 700; open c",
     "primary 1: *c 0,0 500x600; hidden a b"},
    /* moves */
    {"to the next free place, over a window", "one",
     "canvas; open a; open b; open c; move-toward a east",
     "primary 1: b 0,0 500x600, *c 500,0 500x600; hidden a"},
    {"with nothing at that side it goes on by its own size", "one",
     "canvas; open a; open b; move-toward b south", "primary 1: *b 500,0 500x600; hidden a"},
    {"up to the next one when there is a gap", "one",
     "canvas; open a; open b; open c; close b; move-toward c west; focus a",
     "primary 1: *a 0,0 500x600, c 500,0 500x600"},
    {"two change places, and each takes the size of the other", "one",
     "canvas; open a; open b; width a 0.3; swap a b", "primary 1: a 500,0 500x600, *b 0,0 300x600"},
    {"beside another one", "one", "canvas; open a; open b; open c; beside c a south; view 0 -300",
     "primary 1: a 0,-300 500x600, b 500,-300 500x600, *c 0,300 500x600"},
    {"a drop goes to the nearest free place", "one",
     "new-size 0.5 0.5; canvas; open a; open b; drop b 40,350 500x300",
     "primary 1: a 0,0 500x300, *b 0,300 500x300"},
    {"the nearest one can be its own", "one",
     "new-size 0.5 0.5; canvas; open a; open b; open c; refused drop c 480,20 500x300; drop c "
     "20,20 500x300",
     "primary 1: a 0,0 500x300, b 500,0 500x300, *c 0,300 500x300"},
    /* any place */
    {"a drop stays where it is", "one",
     "free on; new-size 0.3 0.3; canvas; open a; open b; drop b 537,263 300x180",
     "primary 1: a 0,0 300x180, *b 537,263 300x180"},
    {"near an edge it goes there", "one",
     "free on; new-size 0.3 0.3; canvas; open a; open b; drop b 400,300 300x180; "
     "drop b 308,-7 300x180",
     "primary 1: a 0,0 300x180, *b 300,0 300x180"},
    {"a little farther it does not", "one",
     "free on; new-size 0.3 0.3; canvas; open a; open b; drop b 309,9 300x180",
     "primary 1: a 0,0 300x180, *b 309,9 300x180"},
    {"each axis for itself", "one",
     "free on; new-size 0.3 0.3; canvas; open a; open b; drop b 305,90 300x180",
     "primary 1: a 0,0 300x180, *b 300,90 300x180"},
    {"the edges of the view too", "one",
     "free on; new-size 0.3 0.3; canvas; open a; open b; drop b 695,413 300x180",
     "primary 1: a 0,0 300x180, *b 700,420 300x180"},
    {"far from a window its edges are no lines", "one",
     "free on; new-size 0.3 0.3; canvas; open a; open b; drop b 5,300 300x180; drop a 400,5 "
     "300x180; drop b 395,300 300x180",
     "primary 1: a 400,0 300x180, *b 395,300 300x180"},
    {"what is taken goes to the nearest free place", "one",
     "free on; new-size 0.3 0.3; canvas; open a; open b; drop b 250,40 300x180",
     "primary 1: a 0,0 300x180, *b 300,40 300x180"},
    {"around a corner too", "one",
     "free on; new-size 0.3 0.3; canvas; open a; open b; open c; drop b 300,20 300x180; drop c "
     "280,190 300x180",
     "primary 1: a 0,0 300x180, b 300,20 300x180, *c 280,200 300x180"},
    {"a gap that is too narrow is none", "one",
     "free on; new-size 0.3 0.3; canvas; open a; open b; open c; drop c 600,400 300x180; "
     "drop b 500,0 300x180; drop c 240,20 300x180",
     "primary 1: a 0,0 300x180, b 500,0 300x180, *c 240,180 300x180"},
    {"partly out of view it stays, and so does the view", "one",
     "free on; new-size 0.3 0.3; canvas; open a; open b; drop b 850,300 300x180",
     "primary 1: a 0,0 300x180, *b 850,300 300x180"},
    {"another layout and back", "one",
     "free on; new-size 0.3 0.3; canvas; open a; open b; drop b 537,263 300x180; tree; canvas",
     "primary 1: a 0,0 300x180, *b 537,263 300x180"},
    {"without the setting what lies there stays", "one",
     "free on; new-size 0.3 0.3; canvas; open a; open b; drop b 537,263 300x180; free off",
     "primary 1: a 0,0 300x180, *b 537,263 300x180"},
    {"by a number of pixels", "one",
     "free on; new-size 0.3 0.3; canvas; open a; open b; shift b 37 21; shift b -3 1",
     "primary 1: a 0,0 300x180, *b 334,22 300x180"},
    {"up to the next window, and then not", "one",
     "free on; new-size 0.3 0.3; canvas; open a; open b; shift b 15 0; shift b -20 0; refused "
     "shift b -20 0",
     "primary 1: a 0,0 300x180, *b 300,0 300x180"},
    {"to a box with a size", "one",
     "free on; new-size 0.3 0.3; canvas; open a; open b; place b 411,123 222x333; refused place b "
     "411,123 222x333",
     "primary 1: a 0,0 300x180, *b 411,123 222x333"},
    /* sizes */
    {"a larger window pushes what is in the way", "one",
     "canvas; open a; open b; open c; focus a; side a east 100; view 500 0",
     "primary 1: *a -500,0 600x600, b 100,0 500x600, c 600,0 500x600"},
    {"and a smaller one pulls nothing back", "one",
     "canvas; open a; open b; focus a; side a east 100; side a east -200",
     "primary 1: *a 0,0 400x600, b 600,0 500x600"},
    {"only what is on its line", "one",
     "new-size 0.5 0.5; canvas; open a; open b; open c; side c west 100; side b south 50",
     "primary 1: a 0,0 500x300, b 500,0 500x350, *c 400,350 600x300"},
    {"to the left and up too", "one", "canvas; open a; open b; side b west 100",
     "primary 1: a -100,0 500x600, *b 400,0 600x600"},
    {"down to the minimum, and up to the view", "one",
     "canvas; open a; side a east -1000; refused side a east -1; side a east 5000; refused side a "
     "east 1",
     "primary 1: *a 0,0 1000x600"},
    {"a ratio is the width", "one", "canvas; open a; open b; ratio a 0.3",
     "primary 1: a 0,0 300x600, *b 500,0 500x600"},
    {"the sides stay free for the gaps", "one", "inset 10; canvas; open a; open b; open c",
     "primary 1: b 10,10 490x580, *c 500,10 490x580; hidden a"},
    {"a view that rests is the same after another layout", "one",
     "canvas; open a; open b; open c; view -250 0; tree; canvas",
     "primary 1: a -250,0 500x600, b 250,0 500x600, *c 750,0 500x600"},
    {"and so is a row", "one",
     "columns; open a; open b; width b 0.7; focus a; hover b; tree; columns",
     "primary 1: a 0,0 500x600, *b 500,0 700x600"},
    {"a monitor comes back and the view is where it was, to the pixel", "one",
     "new-size 0.5002 1; canvas; open a; open b; unplug primary; parent a b; "
     "plug primary",
     "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"and so does a row", "one",
     "columns; open a; open b; open c; width a 0.5002; width b 0.5002; focus a; focus b; "
     "unplug primary; parent a b; plug primary",
     "primary 1: a 0,0 500x600, *b 500,0 500x600; hidden c"},
    /* other layouts */
    {"at first each window has the box that it had", "one", "open a; open b; open c; canvas",
     "primary 1: a 0,0 500x600, b 500,0 500x300, *c 500,300 500x300"},
    {"also after columns", "one", "columns; open a; open b; open c; canvas",
     "primary 1: b 0,0 500x600, *c 500,0 500x600; hidden a"},
    {"the view goes to the window that a hover chose in a row", "one",
     "canvas; open a; open b; move-toward b south; move-toward b south; focus a; columns; hover b; "
     "canvas",
     "primary 1: *b 500,0 500x600; hidden a"},
    {"after monocle that of the tree", "one", "open a; open b; monocle; canvas",
     "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"the tree is as before", "one", "open a; open b; open c; canvas; move-toward c east; tree",
     "primary 1: a 0,0 500x600, b 500,0 500x300, *c 500,300 500x300"},
    {"and back on the canvas the places", "one",
     "open a; open b; open c; canvas; move-toward c south; tree; swap a b; canvas; view 0 -100",
     "primary 1: a 0,-200 500x600, b 500,-200 500x300, *c 500,400 500x300"},
    {"a window that is new since then gets a free place", "one",
     "canvas; open a; tree; open b; canvas", "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"also when only a hidden one was there before", "one",
     "canvas; open a; conceal a; tree; open b; open c; canvas; focus a",
     "primary 1: *a 0,0 500x600, b 500,0 500x600; hidden c"},
    {"one that floats leaves a hole and comes back to it", "one",
     "canvas; open a; open b; open c; focus b; float b; tile b",
     "primary 1: *b 0,0 500x600, c 500,0 500x600; hidden a"},
    {"or to another place when the hole is gone", "one",
     "canvas; open a; open b; float a; focus b; open c; tile a",
     "primary 1: b 500,0 500x600, *c 0,0 500x600; hidden a"},
    {"fullscreen covers the canvas and keeps the place", "one",
     "canvas; open a; open b; fullscreen b; fullscreen b off",
     "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"to another subspace and back", "one", "canvas; open a; open b; send b 2; send b 1; focus b",
     "primary 1: a 0,0 500x600, *b 500,0 500x600"},
    {"an unplug and back change nothing", "desktop",
     "canvas; open a; open b; open c; view -250 100; hover b; unplug primary; plug primary",
     "primary 1: a -250,-100 500x600, *b 250,-100 500x600, c 750,-100 500x600; secondary 4; "
     "reference 4"},
};

/* The words from the second one on are the keys of all monitors, from both ends. */
static bool is_order(const struct shale_model *model, char words[5][16]) {
	int count = 0;
	shale_id id = 0;
	while ((id = shale_monitor_next(model, id, true)) != 0) {
		count++;
		if (count > 4 || monitor_named(model, words[count]) != id) {
			return false;
		}
	}
	while ((id = shale_monitor_next(model, id, false)) != 0) {
		if (count == 0 || monitor_named(model, words[count]) != id) {
			return false;
		}
		count--;
	}
	return count == 0;
}

/* The words from the third one on are the subspaces of the monitor, from both ends. */
static bool has_subspaces(const struct shale_model *model, char words[5][16]) {
	shale_id monitor = monitor_named(model, words[1]), id = 0;
	int count = 1;
	while ((id = shale_subspace_next_on(model, monitor, id, true)) != 0) {
		count++;
		if (count > 4 || subspace_named(model, words[count]) != id) {
			return false;
		}
	}
	while ((id = shale_subspace_next_on(model, monitor, id, false)) != 0) {
		if (count == 1 || subspace_named(model, words[count]) != id) {
			return false;
		}
		count--;
	}
	return count == 1;
}

/* False: it is not one of these steps. "-" names nothing, which is 0. */
static bool run_place_step(const struct world *world, char words[5][16], bool *answer) {
	const struct shale_model *model = &world->model;
	shale_id monitor = monitor_named(model, words[1]);
	if (strcmp(words[0], "target") == 0) {
		*answer = model->now.monitors[shale_id_row(monitor)].subspace ==
			  subspace_named(model, words[2]);
	} else if (strcmp(words[0], "toward") == 0) { /* its window, else its monitor */
		struct shale_target found = shale_window_find_target(
		    model, window_named(world, words[1]), direction_of(words[2]));
		shale_id wanted = window_named(world, words[3]);
		*answer = found.window == wanted &&
			  (wanted != 0 || found.monitor == monitor_named(model, words[3]));
	} else if (strcmp(words[0], "home") == 0) {
		*answer = shale_subspace_find_home(model, subspace_named(model, words[1])) ==
			  monitor_named(model, words[2]);
	} else if (strcmp(words[0], "seen") == 0) {
		*answer = shale_window_find_subspace(model, window_named(world, words[1])) ==
			  subspace_named(model, words[2]);
	} else if (strcmp(words[0], "has") == 0) {
		*answer = has_subspaces(model, words);
	} else if (strcmp(words[0], "order") == 0) {
		*answer = is_order(model, words);
	} else {
		return false;
	}
	return true;
}

/* A monitor goes by the name that the user gave, or by its connector. One that is too long is none.
 */
static bool check_names(void) {
	char longer[SHALE_NAME_SIZE + 1];
	memset(longer, 'x', sizeof(longer) - 1);
	longer[SHALE_NAME_SIZE] = '\0';
	struct shale_model model;
	shale_model_init(&model);
	shale_id id = shale_monitor_connect(&model, DISPLAYS[0]);
	const struct shale_monitor *monitor = shale_monitor_find(&model, id);
	const char *connector = DISPLAYS[0].connector;
	bool passed = strcmp(shale_monitor_name(monitor), connector) == 0;
	passed = passed && !shale_monitor_set_name(&model, id, longer);
	passed = passed && strcmp(shale_monitor_name(monitor), connector) == 0;
	passed = passed && shale_monitor_set_name(&model, id, longer + 1);
	passed = passed && strcmp(shale_monitor_name(monitor), longer + 1) == 0;
	passed = passed && shale_monitor_set_name(&model, id, "");
	passed = passed && strcmp(shale_monitor_name(monitor), connector) == 0;
	shale_model_finish(&model);
	if (!passed) {
		printf("FAIL names\n");
	}
	return passed;
}

/* The view is 1000x600 at 100,50. All that there is begins at the same corner. */
static bool check_follow(void) {
	static const struct {
		const char *name;
		struct shale_box box;
		bool rests;
		int x, y;
	} FOLLOWS[] = {
	    {"in view", {500, 300, 500, 300}, false, 100, 50},
	    {"past the right side", {800, 0, 500, 600}, false, -200, 50},
	    {"past the lower side", {0, 400, 1000, 500}, false, 100, -250},
	    {"past the upper left corner", {-300, -200, 500, 300}, false, 400, 250},
	    {"larger than the view, its left side counts", {200, 0, 1200, 600}, false, -100, 50},
	    {"a part is in view, and it rests", {800, 400, 500, 500}, true, 100, 50},
	    {"above the view, also when it rests", {0, -600, 1000, 600}, true, 100, 650},
	};
	const struct shale_box view = {100, 50, 1000, 600};
	bool good = true;
	for (size_t i = 0; i < sizeof(FOLLOWS) / sizeof(FOLLOWS[0]); i++) {
		struct shale_box all = view;
		shale_pan_follow(&all, FOLLOWS[i].box, view, FOLLOWS[i].rests);
		if (all.x != FOLLOWS[i].x || all.y != FOLLOWS[i].y) {
			printf("the view follows, %s: %d,%d and not %d,%d\n", FOLLOWS[i].name,
			       all.x, all.y, FOLLOWS[i].x, FOLLOWS[i].y);
			good = false;
		}
	}
	return good;
}

int main(void) {
	int failed = (check_limits() ? 0 : 1) + (check_names() ? 0 : 1) + (check_follow() ? 0 : 1);
	int count = 2;
	for (size_t i = 0; i < sizeof(CASES) / sizeof(CASES[0]); i++, count++) {
		failed += !run_case(&CASES[i]);
	}
	for (size_t i = 0; i < sizeof(MONITOR_CASES) / sizeof(MONITOR_CASES[0]); i++, count++) {
		failed += !run_case(&MONITOR_CASES[i]);
	}
	for (size_t i = 0; i < sizeof(PLACE_CASES) / sizeof(PLACE_CASES[0]); i++, count++) {
		failed += !run_case(&PLACE_CASES[i]);
	}
	for (size_t i = 0; i < sizeof(SCROLL_CASES) / sizeof(SCROLL_CASES[0]); i++, count++) {
		failed += !run_case(&SCROLL_CASES[i]);
	}
	for (size_t i = 0; i < sizeof(SPAN_CASES) / sizeof(SPAN_CASES[0]); i++, count++) {
		failed += !run_case(&SPAN_CASES[i]);
	}
	for (size_t i = 0; i < sizeof(PLANE_CASES) / sizeof(PLANE_CASES[0]); i++, count++) {
		failed += !run_case(&PLANE_CASES[i]);
	}
	for (size_t i = 0; i < sizeof(CANVAS_CASES) / sizeof(CANVAS_CASES[0]); i++, count++) {
		failed += !run_case(&CANVAS_CASES[i]);
	}
	printf("%d cases, %d failed\n", count + 1, failed);
	return failed == 0 ? 0 : 1;
}
