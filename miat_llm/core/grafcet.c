/* grafcet.c - controllers synthesized from the GRAFCET models (MIAT step 5).
 *
 * Synthesis rules (MIAT, course chapter 4) applied mechanically:
 *  - every GRAFCET step  = one global boolean state register xN (one-hot)
 *  - every transition    = one if: (source active AND condition) -> source=0, target=1
 *  - sub-GRAFCET         = function grafcetN(); started by the parent register,
 *                          finished when the parent sees the child's end register,
 *                          the parent transition clears the end register and
 *                          resets the child initial register (x1=0; x15=0; x10=1; x2=1;)
 *  - Divergence AND      = one if setting all branch registers
 *  - Convergence AND     = one if testing all branch registers
 *  - single-token models use an else-if chain; models with AND use independent ifs
 * Conditions come from the snapshot `c` taken by sampleInputs() at the top of
 * grafcet0() (clock-sampling semantics). No computation happens inside an if.
 * THIS FILE IS NOT HAND-TUNED: change the GRAFCET, then re-apply the rules.
 */
#include "miat_sys.h"
#include "hw_accel.h"

int x0, x1, x2, x3, x4, x5, x6;
int x10, x11, x12, x13, x14, x15;
int x20, x21, x22, x23, x24;
int x30, x31, x32, x33, x34;
int x40, x41, x42, x43, x44, x45;
#ifdef VID_TIMEBASE
int x46;                 /* G4 time gate (A46) */
int x60, x61;            /* G6 clock service   */
#endif
int x50, x51, x52, x53, x54, x55, x56, x57, x58;

static void action0(void);
static void grafcet1(void); static void action1(void);
static void grafcet2(void); static void action2(void);
static void grafcet3(void); static void action3(void);
static void grafcet4(void); static void action4(void);
#ifdef VID_TIMEBASE
static void grafcet6(void);
#endif
static void grafcet5(void); static void action5(void);

#ifdef HW_ACCEL
#define G5_END x58      /* end register of the accelerated G5 */
#else
#define G5_END x56      /* end register of the software G5    */
#endif

/* ------------------------------------------------------------------ Reset */
void rst(void)
{
	x0 = 1; x10 = 1; x20 = 1; x30 = 1; x40 = 1; x50 = 1;     /* initial steps */
	x1 = x2 = x3 = x4 = x5 = x6 = 0;
	x11 = x12 = x13 = x14 = x15 = 0;
	x21 = x22 = x23 = x24 = 0;
	x31 = x32 = x33 = x34 = 0;
	x41 = x42 = x43 = x44 = x45 = 0;
#ifdef VID_TIMEBASE
	x46 = 0;
	x60 = 1; x61 = 0;                                        /* G6 initial step */
	f_vid_due = f_vid_late = 0;
#endif
	x51 = x52 = x53 = x54 = x55 = x56 = x57 = x58 = 0;
	/* outputs and flags */
	f_init_ok = f_init_fail = f_imu_ok = f_refresh = f_need_open = f_vid_ok = 0;
	f_frame_ready = f_eof = f_hdr_ok = f_ent_ok = f_mcu_left = f_decode_req = f_quit = 0;
	f_hw_done = f_pref_done = f_pref_ok = 0;
	g_act = ACT_UNKNOWN;
}

/* ------------------------------------------------ G0: main controller (A0) */
void grafcet0(void)
{
	sampleInputs();                                                     /* (1) input sampling */
#ifdef VID_TIMEBASE
	grafcet6();                                                         /* G6 runs in parallel */
#endif

	if (x0 == 1 && c.init_ok == 1) {                                    /* T0a 0 -> 1 */
		x0 = 0; x1 = 1;
	}
	else if (x0 == 1 && c.init_fail == 1) {                             /* T0b 0 -> 6 */
		x0 = 0; x6 = 1;
	}
	else if (x1 == 1 && x15 == 1) {                                     /* T1  1 -> 2  (G1 done) */
		x1 = 0; x15 = 0; x10 = 1; x2 = 1;
	}
	else if (x2 == 1 && x24 == 1 && c.menu == 1 && c.decode_req == 0) { /* T2a 2 -> 1 */
		x2 = 0; x24 = 0; x20 = 1; x1 = 1;
	}
	else if (x2 == 1 && x24 == 1 && c.menu == 1 && c.decode_req == 1) { /* T2b 2 -> 5  (menu card) */
		x2 = 0; x24 = 0; x20 = 1; x5 = 1;
	}
	else if (x2 == 1 && x24 == 1 && c.app == 1 && c.pic == 1) {         /* T2c 2 -> 3 */
		x2 = 0; x24 = 0; x20 = 1; x3 = 1;
	}
	else if (x2 == 1 && x24 == 1 && c.app == 1 && c.media == 1) {       /* T2d 2 -> 4 */
		x2 = 0; x24 = 0; x20 = 1; x4 = 1;
	}
	else if (x3 == 1 && x34 == 1 && c.decode_req == 1) {                /* T3a 3 -> 5 */
		x3 = 0; x34 = 0; x30 = 1; x5 = 1;
	}
	else if (x3 == 1 && x34 == 1 && c.decode_req == 0) {                /* T3b 3 -> 1 */
		x3 = 0; x34 = 0; x30 = 1; x1 = 1;
	}
	else if (x4 == 1 && x45 == 1 && c.decode_req == 1) {                /* T4a 4 -> 5 */
		x4 = 0; x45 = 0; x40 = 1; x5 = 1;
	}
	else if (x4 == 1 && x45 == 1 && c.decode_req == 0) {                /* T4b 4 -> 1 */
		x4 = 0; x45 = 0; x40 = 1; x1 = 1;
	}
	else if (x5 == 1 && G5_END == 1) {                                  /* T5  5 -> 1  (G5 done) */
		x5 = 0; G5_END = 0; x50 = 1; x1 = 1;
	}
	action0();                                                          /* (3) actions */
}

static void action0(void)
{
	if      (x0 == 1) sysInit();
	else if (x1 == 1) grafcet1();       /* A1 detect gesture        */
	else if (x2 == 1) grafcet2();       /* A2 manage applications   */
	else if (x3 == 1) grafcet3();       /* A3 photo album           */
	else if (x4 == 1) grafcet4();       /* A4 video player          */
#ifdef STRIP_SCAN
	/* A5: G5 goes on by itself to the end of a row of MCUs (one strip of the panel), then G0 has its turn.
	 * Same steps, same transitions; its three inputs are sampled before every evolution. */
	else if (x5 == 1) { do { sampleDecode(); grafcet5(); } while (x56 == 0 && !(x55 == 1 && f_row_done)); }
#else
	else if (x5 == 1) grafcet5();       /* A5 decode JPEG           */
#endif
	else if (x6 == 1) safeStop();
}

/* ---------------------------------------------- G1: detect gesture (A1) */
static void grafcet1(void)
{
	if      (x10 == 1 && x1 == 1)          { x10 = 0; x11 = 1; }    /* T10 start            */
	else if (x11 == 1 && c.tick == 1)      { x11 = 0; x12 = 1; }    /* T11a sample due      */
	else if (x11 == 1 && c.tick == 0)      { x11 = 0; x15 = 1; }    /* T11b no sample       */
	else if (x12 == 1 && c.imu_ok == 1)    { x12 = 0; x13 = 1; }    /* T12a                 */
	else if (x12 == 1 && c.imu_ok == 0)    { x12 = 0; x15 = 1; }    /* T12b bus error       */
	else if (x13 == 1)                     { x13 = 0; x14 = 1; }    /* T13 =1               */
	else if (x14 == 1)                     { x14 = 0; x15 = 1; }    /* T14 =1               */
	else if (x15 == 1)                     { x15 = 0; x10 = 1; }    /* T15 =1 (parent resets first) */
	action1();
}

static void action1(void)
{
	if      (x11 == 1) clearAction();
	else if (x12 == 1) readImu();           /* A11 */
	else if (x13 == 1) classifyAction();    /* A12 */
	else if (x14 == 1) detectLongPress();   /* A13 */
}

/* ------------------------------------------ G2: manage applications (A2) */
static void grafcet2(void)
{
	if      (x20 == 1 && x2 == 1 && c.menu == 1 && c.go == 0)    { x20 = 0; x21 = 1; } /* T20a */
	else if (x20 == 1 && x2 == 1 && c.menu == 1 && c.go == 1)    { x20 = 0; x22 = 1; } /* T20b */
	else if (x20 == 1 && x2 == 1 && c.app == 1 && c.leave == 1)  { x20 = 0; x23 = 1; } /* T20c */
	else if (x20 == 1 && x2 == 1 && c.app == 1 && c.leave == 0)  { x20 = 0; x24 = 1; } /* T20d */
	else if (x21 == 1)                                           { x21 = 0; x24 = 1; } /* T21 =1 */
	else if (x22 == 1)                                           { x22 = 0; x24 = 1; } /* T22 =1 */
	else if (x23 == 1)                                           { x23 = 0; x24 = 1; } /* T23 =1 */
	else if (x24 == 1)                                           { x24 = 0; x20 = 1; } /* T24 =1 */
	action2();
}

static void action2(void)
{
	if      (x21 == 1) navigateMenu();      /* A21 */
	else if (x22 == 1) appEnter();          /* A22 */
	else if (x23 == 1) appExit();           /* A23 */
}

/* ------------------------------------------------- G3: photo album (A3) */
static void grafcet3(void)
{
	if      (x30 == 1 && x3 == 1)          { x30 = 0; x31 = 1; }    /* T30 start      */
	else if (x31 == 1 && c.refresh == 1)   { x31 = 0; x32 = 1; }    /* T31a           */
	else if (x31 == 1 && c.refresh == 0)   { x31 = 0; x34 = 1; }    /* T31b           */
	else if (x32 == 1)                     { x32 = 0; x33 = 1; }    /* T32 =1         */
	else if (x33 == 1)                     { x33 = 0; x34 = 1; }    /* T33 =1         */
	else if (x34 == 1)                     { x34 = 0; x30 = 1; }    /* T34 =1         */
	action3();
}

static void action3(void)
{
	if      (x31 == 1) checkSwitch();       /* A31 */
	else if (x32 == 1) selectNextImage();   /* A32 */
	else if (x33 == 1) loadImage();         /* A33 */
}

/* ------------------------------------------------- G4: video player (A4) */
static void grafcet4(void)
{
	if      (x40 == 1 && x4 == 1)                            { x40 = 0; x41 = 1; } /* T40   */
	else if (x41 == 1 && c.need_open == 1)                   { x41 = 0; x42 = 1; } /* T41a  */
	else if (x41 == 1 && c.need_open == 0)                   { x41 = 0; x43 = 1; } /* T41b  */
	else if (x42 == 1 && c.vid_ok == 1)                      { x42 = 0; x43 = 1; } /* T42a  */
	else if (x42 == 1 && c.vid_ok == 0)                      { x42 = 0; x45 = 1; } /* T42b  */
#ifdef VID_TIMEBASE
	else if (x43 == 1 && c.frame_ready == 1)                 { x43 = 0; x46 = 1; } /* T43a  */
	else if (x43 == 1 && c.frame_ready == 0 && c.eof == 1)   { x43 = 0; x42 = 1; } /* T43b  */
	else if (x46 == 1 && c.vid_due == 1)                     { x46 = 0; x45 = 1; } /* T46a  */
	else if (x46 == 1 && c.vid_late == 1)                    { x46 = 0; x43 = 1; } /* T46b  */
	/* 46 with neither: too early, no transition is true -> the step waits */
#else
	else if (x43 == 1 && c.frame_ready == 1)                 { x43 = 0; x44 = 1; } /* T43a  */
	else if (x43 == 1 && c.frame_ready == 0 && c.eof == 1)   { x43 = 0; x42 = 1; } /* T43b  */
	else if (x44 == 1)                                       { x44 = 0; x45 = 1; } /* T44 =1 */
#endif
	else if (x45 == 1)                                       { x45 = 0; x40 = 1; } /* T45 =1 */
	action4();
}

static void action4(void)
{
	if      (x41 == 1) handleVideoGesture();  /* A41 */
	else if (x42 == 1) openVideo();           /* A42 */
	else if (x43 == 1) extractFrame();        /* A43 */
#ifdef VID_TIMEBASE
	else if (x46 == 1) frameDue();            /* A46 */
#else
	else if (x44 == 1) adjustCpuFreq();       /* A44 */
#endif
}

#ifdef VID_TIMEBASE
/* ------------------------------------- G6: clock service (A61), parallel to G0 */
static void action6(void);

static void grafcet6(void)
{
	if      (x60 == 1 && c.clk_due == 1) { x60 = 0; x61 = 1; }   /* T60   */
	else if (x61 == 1)                   { x61 = 0; x60 = 1; }   /* T61 =1 */
	action6();
}

static void action6(void)
{
	if (x61 == 1) chooseCpuFreq();            /* A61 */
}
#endif

#ifndef HW_ACCEL
/* ------------------------------------- G5: decode JPEG, software (A5) */
static void grafcet5(void)
{
	if      (x50 == 1 && x5 == 1)                    { x50 = 0; x51 = 1; }  /* T50   */
	else if (x51 == 1 && c.hdr_ok == 1)              { x51 = 0; x52 = 1; }  /* T51a  */
	else if (x51 == 1 && c.hdr_ok == 0)              { x51 = 0; x56 = 1; }  /* T51b  */
	else if (x52 == 1 && c.ent_ok == 1)              { x52 = 0; x53 = 1; }  /* T52a  */
	else if (x52 == 1 && c.ent_ok == 0)              { x52 = 0; x56 = 1; }  /* T52b  */
	else if (x53 == 1)                               { x53 = 0; x54 = 1; }  /* T53 =1 */
	else if (x54 == 1)                               { x54 = 0; x55 = 1; }  /* T54 =1 */
	else if (x55 == 1 && c.mcu_left == 1)            { x55 = 0; x52 = 1; }  /* T55a  */
	else if (x55 == 1 && c.mcu_left == 0)            { x55 = 0; x56 = 1; }  /* T55b  */
	else if (x56 == 1)                               { x56 = 0; x50 = 1; }  /* T56 =1 */
	action5();
}

static void action5(void)
{
	if      (x51 == 1) parseHeader();       /* A51 */
	else if (x52 == 1) entropyDecode();     /* A52 */
	else if (x53 == 1) inverseDct();        /* A53 */
	else if (x54 == 1) colorConvert();      /* A54 */
	else if (x55 == 1) pushBlock();         /* A55 */
}
#else
/* ------------------------- G5: decode JPEG with the pixel accelerator (A5')
 * 53 (hardware: A53+A54 pixel pipeline on MCU k) and 54 (software: entropy
 * decode of MCU k+1) run in parallel: Divergence AND after 52 / 55,
 * Convergence AND into 55. Independent ifs (AND structure), written in
 * reverse flow order so that a register set by one if is not tested by a
 * later if of the same scan. The only backward edge (T55a -> 53/54) is
 * guarded by hw_done / pref_done, which the actions of 52 and 55 clear, so a
 * token never moves through two steps in one scan.                       */
static void grafcet5(void)
{
	if (x58 == 1)                               { x58 = 0; x50 = 1; }           /* T58 =1 (parent resets first) */
	if (x55 == 1 && c.mcu_left == 1 && c.pref_ok == 1)
	                                            { x55 = 0; x53 = 1; x54 = 1; }  /* T55a AND div  */
	if (x55 == 1 && (c.mcu_left == 0 || c.pref_ok == 0))
	                                            { x55 = 0; x58 = 1; }           /* T55b          */
	if (x53 == 1 && x54 == 1 && c.hw_done == 1 && c.pref_done == 1)
	                                            { x53 = 0; x54 = 0; x55 = 1; }  /* T53 AND conv  */
	if (x52 == 1 && c.ent_ok == 1)              { x52 = 0; x53 = 1; x54 = 1; }  /* T52a AND div  */
	if (x52 == 1 && c.ent_ok == 0)              { x52 = 0; x58 = 1; }           /* T52b          */
	if (x51 == 1 && c.hdr_ok == 1)              { x51 = 0; x52 = 1; }           /* T51a          */
	if (x51 == 1 && c.hdr_ok == 0)              { x51 = 0; x58 = 1; }           /* T51b          */
	if (x50 == 1 && x5 == 1)                    { x50 = 0; x51 = 1; }           /* T50           */
	action5();
}

static void action5(void)
{
	if (x51 == 1) parseHeader();            /* A51                               */
	if (x52 == 1) entropyDecode();          /* A52 first MCU                     */
	if (x53 == 1) hwPixelPipe();            /* A53+A54 in hardware (START/FINISH) */
	if (x54 == 1) entropyPrefetch();        /* A52 of the next MCU, in parallel  */
	if (x55 == 1) pushBlockHw();            /* A55                               */
}
#endif

