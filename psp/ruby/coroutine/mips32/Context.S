/*
 * MIPS32 O32 (PSP Allegrex) coroutine context switch for Ruby 3.1.
 *
 * Frame layout (96 bytes, 16-byte aligned):
 *   0..31:  $s0..$s7
 *   32:     $fp ($30)
 *   36:     $ra ($31)
 *   40..87: $f20..$f31 (32-bit FPU)
 *   88..95: padding
 */

#define TOKEN_PASTE(x,y) x##y
#define PREFIXED_SYMBOL(prefix,name) TOKEN_PASTE(prefix,name)

.file "Context.S"
.text
.set noreorder
.align 2
.globl PREFIXED_SYMBOL(SYMBOL_PREFIX,coroutine_transfer)
.type PREFIXED_SYMBOL(SYMBOL_PREFIX,coroutine_transfer),@function
.ent PREFIXED_SYMBOL(SYMBOL_PREFIX,coroutine_transfer)

PREFIXED_SYMBOL(SYMBOL_PREFIX,coroutine_transfer):
    addiu   $sp, $sp, -96
    sw      $s0,  0($sp)
    sw      $s1,  4($sp)
    sw      $s2,  8($sp)
    sw      $s3, 12($sp)
    sw      $s4, 16($sp)
    sw      $s5, 20($sp)
    sw      $s6, 24($sp)
    sw      $s7, 28($sp)
    sw      $fp, 32($sp)
    sw      $ra, 36($sp)
    swc1    $f20, 40($sp)
    swc1    $f21, 44($sp)
    swc1    $f22, 48($sp)
    swc1    $f23, 52($sp)
    swc1    $f24, 56($sp)
    swc1    $f25, 60($sp)
    swc1    $f26, 64($sp)
    swc1    $f27, 68($sp)
    swc1    $f28, 72($sp)
    swc1    $f29, 76($sp)
    swc1    $f30, 80($sp)
    swc1    $f31, 84($sp)

    /* Save caller SP, load callee SP */
    sw      $sp, 0($a0)
    lw      $sp, 0($a1)

    lw      $s0,  0($sp)
    lw      $s1,  4($sp)
    lw      $s2,  8($sp)
    lw      $s3, 12($sp)
    lw      $s4, 16($sp)
    lw      $s5, 20($sp)
    lw      $s6, 24($sp)
    lw      $s7, 28($sp)
    lw      $fp, 32($sp)
    lw      $ra, 36($sp)
    lwc1    $f20, 40($sp)
    lwc1    $f21, 44($sp)
    lwc1    $f22, 48($sp)
    lwc1    $f23, 52($sp)
    lwc1    $f24, 56($sp)
    lwc1    $f25, 60($sp)
    lwc1    $f26, 64($sp)
    lwc1    $f27, 68($sp)
    lwc1    $f28, 72($sp)
    lwc1    $f29, 76($sp)
    lwc1    $f30, 80($sp)
    lwc1    $f31, 84($sp)
    addiu   $sp, $sp, 96

    /* Preserve $a0/$a1 for coroutine_start(from, self), set $t9 for PIC/PRX, return from in $v0 */
    move    $t9, $ra
    jr      $ra
    move    $v0, $a0

.end PREFIXED_SYMBOL(SYMBOL_PREFIX,coroutine_transfer)
