/* fd_color_pie.S - A54 on the ESP32-S3's 128-bit vector unit: 16x16 YCbCr 4:2:0 -> RGB565, big-endian,
 * written into a 240-pixel wide strip.  Same result as fd_color_c() in core/fastdec.c for every input.
 *   void fd_color_pie(const int16_t *yuv, uint16_t *dst, const int16_t *k, int16_t *tmp)
 *   a2 yuv: Y0 Y1 Y2 Y3 Cb Cr, 64 values each   a3 dst   a4 k: constants (fd_color_k)   a5 tmp: 48 values
 * TJpgDec divides by 1024 rounding toward zero; the vector shift rounds down, so each chroma term is
 *   max(floor(p / 1024), min(-floor(-p / 1024), 0)). */
#if defined(FD_PIE)
#ifdef FD_IN_FLASH
	.section .text.fd_color_pie, "ax"
#else
	.section .iram1.fd_color_pie, "ax"
#endif
	.align  4
	.global fd_color_pie
	.type   fd_color_pie, @function
fd_color_pie:
	entry   a1, 48
	movi    a6, 512
	add     a6, a2, a6              /* Cb row */
	movi    a7, 480                 /* bytes per strip row */
	movi    a8, 8                   /* chroma rows */
	movi    a13, 128 - 16
	movi    a14, 10
	movi    a15, 3
.Lrow:
	/* ---- chroma terms of 8 columns ---- */
	mov     a9, a4
	ee.vld.128.ip   q0, a6, 0       /* Cb */
	addi    a10, a6, 64
	addi    a10, a10, 64
	ee.vld.128.ip   q1, a10, 0      /* Cr */
	addi    a6, a6, 16
	ee.vld.128.ip   q7, a9, 16      /* 128 */
	ee.vsubs.s16    q0, q0, q7
	ee.vsubs.s16    q1, q1, q7
	wsr.sar a14
	ee.zero.q       q6
	/* R = 1435 cr */
	ee.vld.128.ip   q7, a9, 16      /* 1435 */
	ee.vmul.s16     q2, q1, q7
	ee.vld.128.ip   q7, a9, 16      /* -1435 */
	ee.vmul.s16     q3, q1, q7
	ee.vmax.s16     q3, q3, q6
	ee.vsubs.s16    q3, q6, q3
	ee.vmax.s16     q2, q2, q3
	/* B = 1814 cb */
	ee.vld.128.ip   q7, a9, 16      /* 1814 */
	ee.vmul.s16     q3, q0, q7
	ee.vld.128.ip   q7, a9, 16      /* -1814 */
	ee.vmul.s16     q4, q0, q7
	ee.vmax.s16     q4, q4, q6
	ee.vsubs.s16    q4, q6, q4
	ee.vmax.s16     q3, q3, q4
	/* G = 352 cb + 731 cr */
	ee.zero.qacc
	ee.vld.128.ip   q7, a9, 16      /* 352 */
	ee.vmulas.s16.qacc q0, q7
	ee.vld.128.ip   q7, a9, 16      /* 731 */
	ee.vmulas.s16.qacc q1, q7
	ee.srcmb.s16.qacc q4, a14, 0
	ee.zero.qacc
	ee.vld.128.ip   q7, a9, 16      /* -352 */
	ee.vmulas.s16.qacc q0, q7
	ee.vld.128.ip   q7, a9, 16      /* -731 */
	ee.vmulas.s16.qacc q1, q7
	ee.srcmb.s16.qacc q5, a14, 0
	ee.vmax.s16     q5, q5, q6
	ee.vsubs.s16    q5, q6, q5
	ee.vmax.s16     q4, q4, q5
	/* each term twice side by side: r g b of the left half, then of the right half */
	mov     a10, a5
	ee.orq          q5, q2, q2
	ee.vzip.16      q2, q5
	ee.orq          q6, q4, q4
	ee.vzip.16      q4, q6
	ee.orq          q7, q3, q3
	ee.vzip.16      q3, q7
	ee.vst.128.ip   q2, a10, 16
	ee.vst.128.ip   q4, a10, 16
	ee.vst.128.ip   q3, a10, 16
	ee.vst.128.ip   q5, a10, 16
	ee.vst.128.ip   q6, a10, 16
	ee.vst.128.ip   q7, a10, 16
	wsr.sar a15
	/* ---- two halves of 8 pixels, two rows each ---- */
	mov     a10, a5
	mov     a11, a2                 /* Y of the left half; the right half is 128 bytes on */
	mov     a12, a3
	movi    a9, 2
.Lhalf:
	addi    a9, a9, -1
	/* row 0 -> q7 */
	ee.vld.128.ip   q0, a11, 16
	ee.vld.128.ip   q1, a10, 16
	ee.vld.128.ip   q2, a10, 16
	ee.vld.128.ip   q3, a10, 16
	addi    a14, a4, 9*16
	ee.vadds.s16    q4, q0, q1
	ee.vsubs.s16    q5, q0, q2
	ee.vadds.s16    q6, q0, q3
	ee.zero.q       q0
	ee.vmax.s16     q4, q4, q0
	ee.vmax.s16     q5, q5, q0
	ee.vmax.s16     q6, q6, q0
	ee.vld.128.ip   q0, a14, 16     /* 255 */
	ee.vmin.s16     q4, q4, q0
	ee.vmin.s16     q5, q5, q0
	ee.vmin.s16     q6, q6, q0
	ee.vld.128.ip   q0, a14, 16     /* 0xF8 */
	ee.andq         q4, q4, q0
	ee.vld.128.ip   q0, a14, 16     /* 0xFC */
	ee.andq         q5, q5, q0
	ee.vld.128.ip   q0, a14, 16     /* 2048 */
	ee.vmul.u16     q4, q4, q0
	ee.vld.128.ip   q0, a14, 16     /* 64 */
	ee.vmul.u16     q5, q5, q0
	ee.vld.128.ip   q0, a14, 16     /* 1 */
	ee.vmul.u16     q6, q6, q0
	ee.orq          q4, q4, q5
	ee.orq          q7, q4, q6
	/* row 1 -> q4 */
	ee.vld.128.ip   q0, a11, 0
	addi    a14, a4, 9*16
	ee.vadds.s16    q4, q0, q1
	ee.vsubs.s16    q5, q0, q2
	ee.vadds.s16    q6, q0, q3
	ee.zero.q       q0
	ee.vmax.s16     q4, q4, q0
	ee.vmax.s16     q5, q5, q0
	ee.vmax.s16     q6, q6, q0
	ee.vld.128.ip   q0, a14, 16
	ee.vmin.s16     q4, q4, q0
	ee.vmin.s16     q5, q5, q0
	ee.vmin.s16     q6, q6, q0
	ee.vld.128.ip   q0, a14, 16
	ee.andq         q4, q4, q0
	ee.vld.128.ip   q0, a14, 16
	ee.andq         q5, q5, q0
	ee.vld.128.ip   q0, a14, 16
	ee.vmul.u16     q4, q4, q0
	ee.vld.128.ip   q0, a14, 16
	ee.vmul.u16     q5, q5, q0
	ee.vld.128.ip   q0, a14, 16
	ee.vmul.u16     q6, q6, q0
	ee.orq          q4, q4, q5
	ee.orq          q4, q4, q6
	/* bytes of every pixel swapped: low bytes to q7, high bytes to q4, then high first */
	ee.vunzip.8     q7, q4
	ee.vzip.8       q4, q7
	mov     a14, a12
	ee.vst.128.xp   q4, a14, a7
	ee.vst.128.ip   q7, a14, 0
	add     a11, a11, a13           /* + 128 - 16: the block to the right */
	addi    a12, a12, 16
	bnez    a9, .Lhalf
	movi    a14, 10
	addi    a2, a2, 32              /* two rows of Y */
	add     a3, a3, a7
	add     a3, a3, a7
	addi    a8, a8, -1
	bnei    a8, 4, .Lsame
	movi    a9, 128                 /* the lower pair of Y blocks */
	add     a2, a2, a9
.Lsame:
	bnez    a8, .Lrow_far
	retw.n
.Lrow_far:
	j       .Lrow
	.size   fd_color_pie, . - fd_color_pie
#endif
