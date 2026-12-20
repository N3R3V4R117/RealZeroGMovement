; Exercise the actual bridge with the same registers and branch as the game.
EXTERN RZGComparePitch:PROC
PUBLIC RZGProbeDistance
.const
unity REAL4 1.0
limit REAL4 0.6
delta REAL4 2.2
EXTERN RZGCameraHeight:PROC
PUBLIC RZGProbeHeight
EXTERN RZGThrowPitch:PROC
PUBLIC RZGProbeThrow
.code
RZGProbeThrow PROC FRAME
    push rdi
    .pushreg rdi
    sub rsp,20h
    .allocstack 20h
    .endprolog
    mov rdi,rdx
    xor edx,edx
    call RZGThrowPitch
    add rsp,20h
    pop rdi
    ret
RZGProbeThrow ENDP

RZGProbeHeight PROC FRAME
    push r14
    .pushreg r14
    sub rsp,20h
    .allocstack 20h
    .endprolog
    mov r14,rdx
    xor edx,edx
    call RZGCameraHeight
    add rsp,20h
    pop r14
    ret
RZGProbeHeight ENDP

RZGProbeDistance PROC FRAME
    push rbx
    .pushreg rbx
    push rdi
    .pushreg rdi
    sub rsp, 48h
    .allocstack 48h
    vmovaps [rsp+20h], xmm9
    .savexmm128 xmm9, 20h
    vmovaps [rsp+30h], xmm13
    .savexmm128 xmm13, 30h
    .endprolog
    mov rdi, rcx
    mov rbx, rdx
    vmovaps xmm9, xmm2
    vxorps xmm13, xmm13, xmm13
    vmovss xmm1, unity
    call RZGComparePitch
    jae full
    vaddss xmm0, xmm9, limit
    vdivss xmm2, xmm0, limit
    vmaxss xmm1, xmm2, xmm13
full:
    vmulss xmm1, xmm1, delta
    vmulss xmm0, xmm1, xmm3
    vmovaps xmm9, [rsp+20h]
    vmovaps xmm13, [rsp+30h]
    add rsp, 48h
    pop rdi
    pop rbx
    ret
RZGProbeDistance ENDP
END
