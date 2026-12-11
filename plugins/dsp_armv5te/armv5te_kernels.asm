; armv5te_kernels.asm -- ARMv5TE DSP kernels (SMULBB / SMLABB / SMULWB / QADD)
; Assembled with VS2008 armasm.exe -CPU XSCALE -32
; WinCE ARM/Thumb interworking safe (bx lr, preserves r4-r11).
; Part of WMSSTV (GPLv2).

	AREA |.text|, CODE, READONLY, ALIGN=2
	CODE32

	EXPORT armv5te_self_test_asm
	EXPORT armv5te_dot_iq_asm
	EXPORT armv5te_fft_btr_asm

; int armv5te_self_test_asm(void)
; Executes SMULBB, SMLABB, QADD and checks exact arithmetic result.
armv5te_self_test_asm PROC
	ldr     r0, =1234
	ldr     r1, =-567              ; r1 = -567
	smulbb  r2, r0, r1             ; r2 = -699678
	ldr     r3, =1000000
	smlabb  r2, r0, r1, r3         ; r2 = 300322
	qadd    r2, r2, r3             ; r2 = 1300322
	ldr     r3, =1300322
	cmp     r2, r3
	moveq   r0, #1
	movne   r0, #0
	bx      lr
	ENDP

; void armv5te_dot_iq_asm(const int16_t *in_i, const int16_t *in_q,
;                         const int16_t *taps, int32_t ntaps, int32_t *out_iq)
; Computes out_iq[0] = (sum in_i[k]*taps[k]) >> 15, out_iq[1] = (sum in_q[k]*taps[k]) >> 15.
armv5te_dot_iq_asm PROC
	stmfd   sp!, {r4-r9, lr}
	ldr     r9, [sp, #28]          ; r9 = out_iq
	mov     r4, #0                 ; acc_i
	mov     r5, #0                 ; acc_q

dot_loop4
	cmp     r3, #4
	blt     dot_tail
	ldrsh   r6, [r2], #2
	ldrsh   r7, [r0], #2
	ldrsh   r8, [r1], #2
	smlabb  r4, r7, r6, r4
	smlabb  r5, r8, r6, r5

	ldrsh   r6, [r2], #2
	ldrsh   r7, [r0], #2
	ldrsh   r8, [r1], #2
	smlabb  r4, r7, r6, r4
	smlabb  r5, r8, r6, r5

	ldrsh   r6, [r2], #2
	ldrsh   r7, [r0], #2
	ldrsh   r8, [r1], #2
	smlabb  r4, r7, r6, r4
	smlabb  r5, r8, r6, r5

	ldrsh   r6, [r2], #2
	ldrsh   r7, [r0], #2
	ldrsh   r8, [r1], #2
	smlabb  r4, r7, r6, r4
	smlabb  r5, r8, r6, r5

	subs    r3, r3, #4
	bne     dot_loop4
	b       dot_done

dot_tail
	cmp     r3, #0
	ble     dot_done
dot_loop1
	ldrsh   r6, [r2], #2
	ldrsh   r7, [r0], #2
	ldrsh   r8, [r1], #2
	smlabb  r4, r7, r6, r4
	smlabb  r5, r8, r6, r5
	subs    r3, r3, #1
	bne     dot_loop1

dot_done
	mov     r4, r4, asr #11
	mov     r5, r5, asr #11
	str     r4, [r9, #0]
	str     r5, [r9, #4]
	ldmfd   sp!, {r4-r9, lr}
	bx      lr
	ENDP

; void armv5te_fft_btr_asm(int32_t *re, int32_t *im, int32_t half,
;                          const int16_t *wr_ptr, const int16_t *wi_ptr, int32_t step)
; Single butterfly group of size `half` using single-cycle SMULWB.
; r0=re_base, r1=im_base, r2=half, r3=wr_ptr, [sp]=wi_ptr, [sp+4]=step (in int16 elems)
armv5te_fft_btr_asm PROC
	stmfd   sp!, {r4-r11, lr}
	ldr     r4, [sp, #36]          ; r4 = wi_ptr
	ldr     r5, [sp, #40]          ; r5 = step (elements)
	mov     r5, r5, lsl #1         ; r5 = step in bytes
	mov     r6, r2, lsl #2         ; r6 = half * 4 (byte offset to +half)
	mov     r11, r2                ; loop counter = half
btr_loop
	ldrsh   r7, [r3], r5           ; wr
	ldrsh   r8, [r4], r5           ; wi
	ldr     r9, [r0, r6]           ; re[j+half]
	ldr     r10, [r1, r6]          ; im[j+half]
	smulwb  lr, r9, r7             ; (re_v * wr) >> 16
	smulwb  r2, r10, r8            ; (im_v * wi) >> 16
	sub     lr, lr, r2             ; vr_half = ((re_v*wr - im_v*wi) >> 16)
	smulwb  r9, r9, r8             ; (re_v * wi) >> 16
	smulwb  r2, r10, r7            ; (im_v * wr) >> 16
	add     r9, r9, r2             ; vi_half = ((re_v*wi + im_v*wr) >> 16)
	ldr     r7, [r0]               ; ur
	ldr     r8, [r1]               ; ui
	mov     r7, r7, asr #1
	mov     r8, r8, asr #1
	add     r10, r7, lr            ; (ur>>1) + vr_half
	sub     r7, r7, lr             ; (ur>>1) - vr_half
	add     r2, r8, r9             ; (ui>>1) + vi_half
	sub     r8, r8, r9             ; (ui>>1) - vi_half
	str     r10, [r0]
	str     r7, [r0, r6]
	str     r2, [r1]
	str     r8, [r1, r6]
	add     r0, r0, #4
	add     r1, r1, #4
	subs    r11, r11, #1
	bne     btr_loop
	ldmfd   sp!, {r4-r11, lr}
	bx      lr
	ENDP

	END
