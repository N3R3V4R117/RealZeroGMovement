; ThirdPersonState far-camera distance, Steam 1.16.244.0.
; Called in place of the five-byte comparison. The following JAE skips
; only pitch scaling. Preserve all live volatile registers and the exact
; pitch in xmm9 for the rotation matrix built later in the same function.
EXTERN RZGUseFullDistance:PROC
PUBLIC RZGComparePitch
EXTERN RZGRequestHeight:PROC
PUBLIC RZGCameraHeight
EXTERN RZGThrowView:PROC
PUBLIC RZGThrowPitch
EXTERN RZGFinalSweep:PROC
PUBLIC RZGCheckEndpoint
EXTERN RZGShotView:PROC
EXTERN RZGMuzzlePoint:PROC
PUBLIC RZGShotAngles
PUBLIC RZGShotOrigin
EXTERN RZGPatternView:PROC
EXTERN RZGPatternPoint:PROC
PUBLIC RZGPatternAngles
PUBLIC RZGPatternOrigin
EXTERN RZGDrawTrail:PROC
EXTERN RZGTrailLens:PROC
PUBLIC RZGTrailAnimate
PUBLIC RZGTrailProject
.code
; In the tracer update RDI owns the projectile. The world publisher
; takes RCX=node, XMM1=scale. The lens takes RCX=camera, RDX=R8=XYZ.
RZGTrailAnimate PROC
    mov r8,rdi
    jmp RZGDrawTrail
RZGTrailAnimate ENDP
RZGTrailProject PROC
    mov r9,rdi
    jmp RZGTrailLens
RZGTrailProject ENDP

; Angle call: RCX=direction, RDX=yaw output, R8=pitch output.
; Location call: RCX=result, RDX=raw muzzle XYZ, R8=cell or world.
; Add the current shot request in R9, preserving RDI in both cases.
RZGShotAngles PROC
    mov r9,rdi
    jmp RZGShotView
RZGShotAngles ENDP
RZGShotOrigin PROC
    mov r9,rdi
    jmp RZGMuzzlePoint
RZGShotOrigin ENDP

; The late barrel pass keeps its request in RDI and retained child in
; RBX. Both original calls have three arguments. Supply the two extra
; arguments without reusing the caller's stack or changing its inputs.
PatternCall MACRO target
    sub rsp,28h
    .allocstack 28h
    .endprolog
    mov r9,rdi
    mov [rsp+20h],rbx
    call target
    add rsp,28h
    ret
ENDM
RZGPatternAngles PROC FRAME
    PatternCall RZGPatternView
RZGPatternAngles ENDP
RZGPatternOrigin PROC FRAME
    PatternCall RZGPatternPoint
RZGPatternOrigin ENDP

; Only the type-10 player branch at 1B52A6E. RDI is the current
; game request. Preserve the original actor in RCX and return via XMM0.
RZGThrowPitch PROC
    mov rdx, rdi
    jmp RZGThrowView
RZGThrowPitch ENDP

; Original RCX = actor. R14 is the owning ThirdPersonState here.
; Tail-call with the original shadow space and return the native height.
RZGCameraHeight PROC
    mov rdx, r14
    jmp RZGRequestHeight
RZGCameraHeight ENDP

; Both comparison hooks run in the middle of a native function, where
; even registers normally clobbered by a call can contain live values.
SaveComparisonRegisters MACRO
    sub rsp, 0B8h
    .allocstack 0B8h
    .endprolog
    vmovaps [rsp+20h], xmm0
    vmovaps [rsp+30h], xmm1
    vmovaps [rsp+40h], xmm2
    vmovaps [rsp+50h], xmm3
    vmovaps [rsp+60h], xmm4
    vmovaps [rsp+70h], xmm5
    mov [rsp+80h], rax
    mov [rsp+88h], rcx
    mov [rsp+90h], rdx
    mov [rsp+98h], r8
    mov [rsp+0A0h], r9
    mov [rsp+0A8h], r10
    mov [rsp+0B0h], r11
ENDM

RestoreComparisonRegisters MACRO
    mov r11, [rsp+0B0h]
    mov r10, [rsp+0A8h]
    mov r9, [rsp+0A0h]
    mov r8, [rsp+98h]
    mov rdx, [rsp+90h]
    mov rcx, [rsp+88h]
    mov rax, [rsp+80h]
    vmovaps xmm5, [rsp+70h]
    vmovaps xmm4, [rsp+60h]
    vmovaps xmm3, [rsp+50h]
    vmovaps xmm2, [rsp+40h]
    vmovaps xmm1, [rsp+30h]
    vmovaps xmm0, [rsp+20h]
    lea rsp, [rsp+0B8h]         ; keep the flags for the original caller
    ret
ENDM

RZGComparePitch PROC FRAME
    SaveComparisonRegisters
    mov rcx, rdi
    mov rdx, rbx
    call RZGUseFullDistance
    test al, al                 ; clears CF, leaving the multiplier at 1
    jnz restore
    vcomiss xmm9, xmm13         ; original comparison for all other views
restore:
    RestoreComparisonRegisters
RZGComparePitch ENDP

; 1E99111 precedes SETNE R9B. R14 is the live state. RDX is already
; prepared for the finish call at 1E99123, which remains untouched.
RZGCheckEndpoint PROC FRAME
    SaveComparisonRegisters
    mov rcx, r14
    call RZGFinalSweep
    cmp dword ptr [r14+50h], 6
    RestoreComparisonRegisters
RZGCheckEndpoint ENDP
END
